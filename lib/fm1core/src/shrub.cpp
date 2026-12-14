#include "shrub.h"

// strings longer than 65535 characters (a full wavetable bank's base64 is over 100000)
#define ARDUINOJSON_STRING_LENGTH_SIZE 4
#include <ArduinoJson.h>
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>

#include "catalog.h"
#include "hal.h"
#include "memory.h"
#include "midi.h"
#include "sloopfmt.h"

using namespace sloopfmt;  // (pack7, u35, crc32, base64: the same in both)
typedef std::vector<uint8_t> Bytes;

enum { HELLO = 0x20,
       STATE = 0x21,
       GET_PATCH = 0x22,
       SET_PARAMS = 0x23,
       LOAD_PRESET = 0x24,
       LIST_PRESETS = 0x25,
       SAVE_PRESET = 0x26,
       TABLES = 0x28,
       BANK_WRITE = 0x29,
       BANK_COMMIT = 0x2A,
       BANK_CLEAR = 0x2B,
       SLOT = 0x2C,
       BANK_READ = 0x2E,
       SYSTEM = 0x2F };
enum { SLOT_READ,
       SLOT_BEGIN,
       SLOT_DATA,
       SLOT_COMMIT,
       SLOT_RESTORE };
enum { MAP_READ = 0,
       MAP_WRITE = 1,
       NAME = 5,
       SEQS_STATE = 11,
       SEQ_READ = 12,
       SEQ_WRITE = 13,
       SEQ_SELECT = 14,
       SEQ_COPY = 15,
       DRUMS_READ = 17,
       DRUMS_WRITE = 18 };
enum { BEGIN,
       DATA,
       COMMIT };

#define CCS 128
#define MAP_NONE 0x3FFF  // a CC that sets nothing
#define CHUNK 200        // of a slot, a sequence or the drums in one message
#define SLOW 10000       // a request that writes its flash may take this long (ms)
#define NO_REPLY -1
#define STOPPED "The FM-1 stopped answering: keep it plugged in and try again."

// ------------------------------------------------------------------------------------------- talking ---
static uint32_t u14(const uint8_t* p) {
  return (p[0] & 0x7F) | (p[1] & 0x7F) << 7;
}

static void u14(uint32_t v, Bytes& out) {
  out.push_back(v & 0x7F);
  out.push_back(v >> 7 & 0x7F);
}

// cmd with args to device d: what it says of it (0: done), its reply's data in out; or NO_REPLY. What it tells on its
// own (0x40 and up) isn't a reply, and one to a request given up on has another count
static int request(int d, uint8_t cmd, const Bytes& args, Bytes& out, uint32_t ms = 1000, int tries = 1) {
  static std::atomic<uint8_t> count{0};
  for (int t = 0; t < tries; t++) {
    uint8_t c = ++count & 0x7F;
    Bytes msg = {0xF0, 0x22, 0x24, 0x35, cmd, c};
    msg.insert(msg.end(), args.begin(), args.end());
    msg.push_back(0xF7);
    const uint8_t want[] = {0xF0, 0x22, 0x24, 0x35, (uint8_t)(cmd + 0x10), c};
    midi::capture(d, true);
    int rc = NO_REPLY;
    if (midi::sendWait(d, msg.data(), (uint32_t)msg.size(), 500)) {
      Bytes all;
      for (uint32_t start = hal::millis(); rc == NO_REPLY && hal::millis() - start < ms;) {
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        midi::captured(d, all);
        auto at = std::search(all.begin(), all.end(), want, want + sizeof want);
        auto end = std::find(at, all.end(), 0xF7);
        if (end != all.end() && end - at > (int)sizeof want) {
          rc = at[sizeof want];
          out.assign(at + sizeof want + 1, end);
        }
      }
    }
    midi::capture(d, false);
    if (rc != NO_REPLY) {
      return rc;
    }
  }
  return NO_REPLY;
}

static const char* rcText(int rc, const Bytes& r) {
  switch (rc) {
    case 0:
      return 0;
    case NO_REPLY:
      return STOPPED;
    case 1:
      return "The FM-1 says that isn't right for its SHRUB.";
    case 2:
      return "The FM-1's SHRUB doesn't have that: update it.";
    case 3:
      return "The FM-1 doesn't have it.";
    case 4:
      return !r.empty() && r.back() == 2 ? "The FM-1's preset memory is full." : "The FM-1's flash didn't take it.";
  }
  return "The FM-1 didn't take it.";
}

static const char* ask(int d, uint8_t cmd, const Bytes& args, Bytes& out, size_t atLeast = 0) {
  int rc = request(d, cmd, args, out, 1000, 3);
  return rc                     ? rcText(rc, out)
         : out.size() < atLeast ? "The FM-1's answer was too short."
                                : 0;
}

// something read in pieces, each asked for by where it starts. In a reply: the whole length at total, a number that
// changes when the thing does at version (-1: none), the piece from data on. wide: the numbers are 5 bytes, not 2
struct Reading {
  uint8_t cmd;
  Bytes args;
  int total, version, data;
  bool wide;
};

static const char* readAll(int d, const Reading& what, Bytes& out) {
  Bytes r;
  for (int attempt = 0; attempt < 5; attempt++) {
    out.clear();
    uint32_t total = 0;
    int version = -1;
    bool changed = false;
    do {
      Bytes args = what.args;
      what.wide ? u35((uint32_t)out.size(), args) : u14((uint32_t)out.size(), args);
      if (const char* e = ask(d, what.cmd, args, r, what.data)) {
        return e;
      }
      uint32_t t = what.wide ? u35(&r[what.total]) : u14(&r[what.total]);
      int v = what.version < 0 ? -1 : (int)u14(&r[what.version]);
      changed = !out.empty() && (t != total || v != version);
      total = t, version = v;
      if (total > SHRUB_BANK_MAX) {
        return "The FM-1's answer doesn't make sense.";
      }
      Bytes piece = unpack7(r.data() + what.data, r.size() - what.data);
      if (piece.empty()) {
        break;
      }
      out.insert(out.end(), piece.begin(), piece.end());
    } while (!changed && out.size() < total);
    if (!changed && out.size() == total) {
      return 0;
    }
  }
  return "The FM-1 changed while it was read: try again.";
}

// step, which writes the flash: 0, or what request said. When there's no reply it may have done it all the same: once
// it answers again, landed says so, or it goes again
template <typename S, typename L>
static const char* patiently(int d, S step, L landed) {
  Bytes r;
  for (int t = 0; t < 3; t++) {
    r.clear();
    int rc = step(r);
    if (rc != NO_REPLY) {
      return rcText(rc, r);
    }
    midi::Dev v;
    bool back = false;
    for (uint32_t start = hal::millis(); !back && hal::millis() - start < 2 * SLOW && midi::dev(d, v);) {
      back = !request(d, HELLO, {}, r, 500);
    }
    if (!back) {
      return STOPPED;
    }
    hal::log("shrub: no reply to a write (try %d)", t + 1);
    if (landed()) {
      return 0;
    }
  }
  return STOPPED;
}

const char* shrub::info(int d, Info& out, int tries) {
  Bytes r;
  out = Info();
  // protocol, layout (5), parameters, factory presets, slots, factory tables, RAM only, then its version
  if (request(d, HELLO, {}, r, 800, tries) || r.size() < 17) {
    return "The FM-1 didn't answer (is it running SHRUB?).";
  }
  out.proto = (int)u14(&r[0]);
  for (size_t i = out.proto >= 2 ? 16 : 15; i < r.size() && r[i]; i++) {
    if (!out.version.empty() || isdigit(r[i])) {  // (from its number on)
      out.version += (char)r[i];
    }
  }
  return 0;
}

static const char* check(int d, shrub::Info& i) {
  if (const char* e = shrub::info(d, i)) {
    return e;
  }
  return i.proto < SHRUB_PROTOCOL ? "The FM-1's SHRUB is too old for this: update it (Firmware, the Hub has it)." : 0;
}

// what it plays
struct Playing {
  int preset, category;
  std::string name;
};

static std::string nameAt(const uint8_t* p) {
  std::string s;
  for (int i = 0; i < 16 && p[i]; i++) {
    s += (char)p[i];
  }
  while (!s.empty() && s.back() == ' ') {
    s.pop_back();
  }
  return s;
}

static const char* playing(int d, Playing& out) {
  Bytes r;
  if (const char* e = ask(d, STATE, {}, r, 22)) {
    return e;
  }
  out.preset = (int)u14(&r[0]);
  out.category = std::min<int>(r[4], SHRUB_CATEGORIES - 1);
  out.name = nameAt(&r[6]);
  return 0;
}

// its name as it has them: 16 capitals
static void nameBytes(const std::string& s, Bytes& out) {
  for (size_t i = 0; i < 16; i++) {
    int c = i < s.size() ? toupper((unsigned char)s[i]) : 0;
    out.push_back(i < s.size() ? (uint8_t)(c >= 0x20 && c <= 0x7E ? c : ' ') : 0);
  }
}

const char* shrub::presets(int d, std::vector<Preset>& out, int& current) {
  out.clear();
  Playing now;
  if (const char* e = playing(d, now)) {
    return e;
  }
  current = now.preset;
  Bytes r;
  for (uint32_t total = 1; out.size() < total && out.size() < SHRUB_SLOTS;) {
    Bytes args;
    u14((uint32_t)out.size(), args);
    args.push_back(12);  // at most this many
    if (const char* e = ask(d, LIST_PRESETS, args, r, 4)) {
      return e;
    }
    total = u14(&r[2]);
    size_t had = out.size();
    for (size_t i = 4; i + 18 <= r.size() && out.size() < SHRUB_SLOTS; i += 18) {
      Preset p;
      p.category = std::min<int>(r[i], SHRUB_CATEGORIES - 1);
      p.user = r[i + 1] & 1;
      p.lanes = r[i + 1] & 2;
      p.name = nameAt(&r[i + 2]);
      out.push_back(p);
    }
    if (out.size() == had) {
      return "The FM-1 didn't list its presets.";
    }
  }
  return 0;
}

const char* shrub::load(int d, int slot) {
  Bytes args, r;
  u14((uint32_t)slot, args);
  return ask(d, LOAD_PRESET, args, r);
}

// --------------------------------------------------------------------------------------------- files ---
int shrub::Bank::used() const {
  int n = 0;
  for (const Bytes& s : slots) {
    n += !s.empty();
  }
  return n;
}

static std::vector<std::string> files(const char* ext) {
  std::vector<std::string> out;
  std::string dir = catalog::path(SHRUB_DIR);
  if (DIR* d = dir.empty() ? 0 : opendir(dir.c_str())) {
    while (dirent* e = readdir(d)) {
      std::string n = e->d_name;
      size_t k = strlen(ext);
      if (n[0] != '.' && n.size() > k && !strcasecmp(n.c_str() + n.size() - k, ext)) {
        out.push_back(n);
      }
    }
    closedir(d);
  }
  std::sort(out.begin(), out.end(),
            [](const std::string& a, const std::string& b) { return strcasecmp(a.c_str(), b.c_str()) < 0; });
  return out;
}

std::vector<std::string> shrub::banks() {
  return files(".shrubbank");
}

std::vector<std::string> shrub::patches() {
  return files(".shrub");
}

// a file of format, read into text (which doc's strings stay in)
static bool parse(const std::string& name, const char* format, std::vector<char>& text, JsonDocument& doc,
                  std::string& why) {
  FILE* f = fopen(catalog::path(std::string(SHRUB_DIR "/") + name).c_str(), "rb");
  why = "Can't read it from the SD card.";
  if (!f) {
    return false;
  }
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  if (n <= 0 || !roomFor((size_t)n * 3)) {  // (its text, that parsed, and what's in it)
    fclose(f);
    if (n > 0) {
      why = "It's too big for this board's memory.";
    }
    return false;
  }
  text.assign((size_t)n + 1, 0);
  bool ok = fread(text.data(), 1, (size_t)n, f) == (size_t)n;
  fclose(f);
  if (!ok) {
    return false;
  }
  why = "It isn't a SHRUB file of that kind.";
  return !deserializeJson(doc, text.data()) && !strcmp(doc["format"] | "", format);
}

bool shrub::readBank(const std::string& name, Bank& out, std::string& why) {
  out = Bank();
  std::vector<char> text;
  JsonDocument doc;
  if (!parse(name, "shrub-bank", text, doc, why)) {
    return false;
  }
  JsonArray slots = doc["slots"];
  if (slots.isNull() || slots.size() != SHRUB_SLOTS) {
    why = "It's damaged: it hasn't 128 presets.";
    return false;
  }
  int k = 0;
  for (JsonVariant v : slots) {
    std::string n;
    int category;
    if (!v.isNull() && (!unbase64(v | "", out.slots[k]) || !shrubfmt::record(out.slots[k], n, category))) {
      why = "It's damaged: preset " + std::to_string(k + 1) + ".";
      return false;
    }
    k++;
  }
  k = 0;
  for (JsonVariant v : doc["banks"].as<JsonArray>()) {
    if (k == SHRUB_BANKS) {
      break;
    }
    out.hasTables[k] = true;
    if (!v.isNull() && (!unbase64(v | "", out.tables[k]) || !shrubfmt::bankGood(out.tables[k]))) {
      why = "It's damaged: wavetable bank " + std::to_string(k + 1) + ".";
      return false;
    }
    k++;
  }
  if (doc["midiMap"].is<JsonArray>()) {
    out.map.assign(CCS, MAP_NONE);
    for (JsonObject o : doc["midiMap"].as<JsonArray>()) {
      int cc = o["cc"] | -1, nrpn = o["nrpn"] | -1;
      if (cc >= 0 && cc < CCS && nrpn >= 0 && nrpn < MAP_NONE) {
        out.map[cc] = (uint16_t)nrpn;
      }
    }
  }
  if (!unbase64(doc["drums"] | "", out.drums) || out.drums.size() > SHRUB_RECORD_MAX) {
    why = "It's damaged: its drum patterns.";
    return false;
  }
  return true;
}

bool shrub::readPatch(const std::string& name, Patch& out, std::string& why) {
  out = Patch();
  std::vector<char> text;
  JsonDocument doc;
  if (!parse(name, "shrub-patch", text, doc, why)) {
    return false;
  }
  if ((doc["version"] | 1) > 2) {
    why = "It's from a newer SHRUB than this knows.";
    return false;
  }
  out.name = doc["name"] | "";
  if (out.name.empty()) {
    out.name = name.substr(0, name.rfind('.'));
  }
  out.version = doc["shrub"] | "";
  out.category = std::max(0, std::min(doc["category"] | 0, SHRUB_CATEGORIES - 1));
  const char* seqs = doc["seqs"] | "";
  Bytes one[SHRUB_SEQS];
  std::vector<Bytes> ps;
  if (!doc["patch"].is<const char*>() || !unbase64(doc["patch"] | "", out.patch) || !shrubfmt::pieces(out.patch, ps) ||
      !unbase64(*seqs ? seqs : doc["lanes"] | "", out.seqs) || !shrubfmt::splitSeqs(out.seqs, one) ||
      !unbase64(doc["drums"] | "", out.drums) || out.drums.size() > SHRUB_RECORD_MAX) {
    why = "It's damaged.";
    return false;
  }
  out.tables = shrubfmt::tables(out.patch);
  return true;
}

std::string shrub::summary(const Bank& b) {
  int n = b.used(), t = 0;
  for (const Bytes& i : b.tables) {
    t += !i.empty();
  }
  std::string s = n ? std::to_string(n) + " preset" + (n == 1 ? "" : "s") + " of its own" : "The factory presets";
  if (t) {
    s += ", " + std::to_string(t) + " wavetable bank" + (t == 1 ? "" : "s");
  }
  return s + (b.map.empty() ? "" : ", a MIDI map") + (b.drums.empty() ? "" : ", drums");
}

std::string shrub::summary(const Patch& p) {
  std::string s = shrubfmt::CATEGORIES[p.category];
  if (!p.seqs.empty() || !p.drums.empty()) {
    s += std::string(", with ") + (p.seqs.empty() ? "" : "sequences") + (p.seqs.empty() || p.drums.empty() ? "" : " and ") +
         (p.drums.empty() ? "" : "drums");
  }
  return s;
}

static std::string jsonText(const std::string& s) {
  JsonDocument d;
  d.set(s);
  std::string out;
  serializeJson(d, out);
  return out;
}

static std::string jsonText(const Bytes& b) {
  return "\"" + base64(b.data(), b.size()) + "\"";
}

// a new file in /shrub, its name into saved: the first of name(1), name(2), ... that isn't there
template <typename N>
static FILE* create(N name, std::string& saved) {
  std::string dir = catalog::path(SHRUB_DIR);
  if (dir.empty()) {
    return 0;
  }
  mkdir(dir.c_str(), 0777);
  struct stat st;
  int n = 1;
  while (n < 10000 && !stat((dir + "/" + name(n)).c_str(), &st)) {
    n++;
  }
  saved = name(n);
  return fopen((dir + "/" + saved).c_str(), "wb");
}

// the file is whole: closed, or removed if it isn't
static const char* close(FILE* f, const std::string& saved) {
  bool ok = !ferror(f);
  ok = !fclose(f) && ok;
  if (!ok) {
    remove(catalog::path(std::string(SHRUB_DIR "/") + saved).c_str());
  }
  return ok ? 0 : "Can't write it to the SD card.";
}

// ------------------------------------------------------------------------------------------- reading ---
static const char* getSlot(int d, int k, Bytes& out) {
  // op, slot, flags, category, name (16), length, where
  return readAll(d, {SLOT, {SLOT_READ, (uint8_t)k}, 20, -1, 24, false}, out);
}

static const char* getTables(int d, int b, Bytes& out) {
  if (const char* e = readAll(d, {BANK_READ, {(uint8_t)b}, 6, -1, 11, true}, out)) {
    return e;
  }
  for (size_t i = SHRUB_BANK_HEAD; i < SHRUB_BANK_DATA && i < out.size(); i++) {
    out[i] = 0;  // (nothing's kept there: as the editor has them)
  }
  return 0;
}

static const char* getSeq(int d, int k, Bytes& out) {
  return readAll(d, {SYSTEM, {SEQ_READ, (uint8_t)k}, 4, 2, 8, false}, out);
}

static const char* getDrums(int d, Bytes& out) {
  return readAll(d, {SYSTEM, {DRUMS_READ}, 3, 1, 7, false}, out);
}

static const char* getMap(int d, std::vector<uint16_t>& out) {
  Bytes r;
  if (const char* e = ask(d, SYSTEM, {MAP_READ}, r, 1 + 2 * CCS)) {
    return e;
  }
  out.resize(CCS);
  for (int i = 0; i < CCS; i++) {
    out[i] = (uint16_t)u14(&r[1 + 2 * i]);
  }
  return 0;
}

// which sequences have something
static const char* getFilled(int d, uint32_t& filled, int& current) {
  Bytes r;
  if (const char* e = ask(d, SYSTEM, {SEQS_STATE}, r, 8)) {
    return e;
  }
  current = r[1];
  filled = u35(&r[3]);
  return 0;
}

const char* shrub::backup(int d, std::string& saved, Progress p, const char* prefix, Bank* kept) {
  Info i;
  if (const char* e = check(d, i)) {
    return e;
  }
  std::vector<Preset> list;
  int current;
  if (const char* e = presets(d, list, current)) {
    return e;
  }
  if (list.size() != SHRUB_SLOTS) {
    return "The FM-1 didn't list all its presets.";
  }
  Bank own;
  Bank& b = kept ? *kept : own;
  b = Bank();
  // (a wavetable bank is about as much as all the slots)
  const uint32_t total = SHRUB_SLOTS + SHRUB_BANKS * 100;
  for (int k = 0; k < SHRUB_SLOTS; k++) {
    if (list[k].user) {
      if (const char* e = getSlot(d, k, b.slots[k])) {
        return e;
      }
      std::string n;
      int category;
      if (!shrubfmt::record(b.slots[k], n, category)) {
        static std::string why;
        why = "The FM-1's preset " + std::to_string(k + 1) + " didn't read right: nothing was saved.";
        return why.c_str();
      }
    }
    if (p) {
      p(k + 1, total);
    }
  }
  for (int k = 0; k < SHRUB_BANKS; k++) {
    if (const char* e = getTables(d, k, b.tables[k])) {
      return e;
    }
    if (!b.tables[k].empty() && !shrubfmt::bankGood(b.tables[k])) {
      return "The FM-1's wavetables didn't read right: try again.";
    }
    b.hasTables[k] = true;
    if (p) {
      p(SHRUB_SLOTS + (k + 1) * 100, total);
    }
  }
  if (const char* e = getMap(d, b.map)) {
    return e;
  }
  if (const char* e = getDrums(d, b.drums)) {
    return e;
  }

  // written as it goes: all of it as text at once would be most of a megabyte
  FILE* f = create([&](int n) { return std::string(prefix) + "-" + std::to_string(n) + ".shrubbank"; }, saved);
  if (!f) {
    return "Can't write it to the SD card.";
  }
  fprintf(f, "{\"format\": \"shrub-bank\", \"version\": 1, \"name\": %s, \"slots\": [",
          jsonText(saved.substr(0, saved.rfind('.'))).c_str());
  for (int k = 0; k < SHRUB_SLOTS; k++) {
    fprintf(f, "%s\n%s", k ? "," : "", b.slots[k].empty() ? "null" : jsonText(b.slots[k]).c_str());
  }
  fprintf(f, "],\n\"banks\": [");
  for (int k = 0; k < SHRUB_BANKS; k++) {
    fprintf(f, "%s\n%s", k ? "," : "", b.tables[k].empty() ? "null" : jsonText(b.tables[k]).c_str());
  }
  fprintf(f, "],\n\"midiMap\": [");
  bool first = true;
  for (int cc = 0; cc < CCS; cc++) {
    if (b.map[cc] != MAP_NONE) {
      fprintf(f, "%s{\"cc\": %d, \"nrpn\": %d}", first ? "" : ", ", cc, b.map[cc]);
      first = false;
    }
  }
  fprintf(f, "]");
  if (!b.drums.empty()) {
    fprintf(f, ",\n\"drums\": %s", jsonText(b.drums).c_str());
  }
  fprintf(f, "}\n");
  if (const char* e = close(f, saved)) {
    return e;
  }
  hal::log("shrub: %s: %d presets of its own", saved.c_str(), b.used());
  return 0;
}

const char* shrub::save(int d, std::string& saved, Progress p) {
  Info i;
  if (const char* e = check(d, i)) {
    return e;
  }
  Playing now;
  if (const char* e = playing(d, now)) {
    return e;
  }
  Bytes patch, seqs[SHRUB_SEQS], drums;
  // where, length, version
  if (const char* e = readAll(d, {GET_PATCH, {}, 2, 4, 6, false}, patch)) {
    return e;
  }
  std::vector<Bytes> ps;
  if (!shrubfmt::pieces(patch, ps)) {
    return "The FM-1's sound didn't read right: try again.";
  }
  uint32_t filled;
  int current, first = -1, count = 0;
  if (const char* e = getFilled(d, filled, current)) {
    return e;
  }
  for (int k = 0; k < SHRUB_SEQS; k++) {
    if (filled >> k & 1) {
      if (const char* e = getSeq(d, k, seqs[k])) {
        return e;
      }
      first = first < 0 ? k : first;
      count++;
    }
    if (p) {
      p(k + 1, SHRUB_SEQS);
    }
  }
  if (const char* e = getDrums(d, drums)) {
    return e;
  }
  // the user wavetables it plays go with it (two at most)
  std::string tables;
  auto names = shrubfmt::tables(patch);
  for (int b = 0; b < SHRUB_BANKS && !names.empty(); b++) {
    Bytes image;
    if (const char* e = getTables(d, b, image)) {
      return e;
    }
    for (int t = 0; shrubfmt::bankGood(image) && t < image[6] && t < 16; t++) {
      const uint8_t* e = &image[32 + 12 * t];  // name (6), frames, where its data is
      std::string n((const char*)e, strnlen((const char*)e, 6));
      uint32_t frames = e[6] | e[7] << 8, at = SHRUB_BANK_DATA + (e[8] | e[9] << 8 | e[10] << 16), size = frames * 544;
      auto it = std::find(names.begin(), names.end(), n);
      if (it != names.end() && at + size <= image.size()) {
        tables += std::string(tables.empty() ? "" : ", ") + "{\"name\": " + jsonText(n) +
                  ", \"frames\": " + std::to_string(frames) + ", \"data\": \"" + base64(&image[at], size) + "\"}";
        names.erase(it);
      }
    }
  }

  std::string base = shrubfmt::fileName(now.name);
  FILE* f = create([&](int n) { return base + (n > 1 ? " " + std::to_string(n) : "") + ".shrub"; }, saved);
  if (!f) {
    return "Can't write it to the SD card.";
  }
  fprintf(f, "{\"format\": \"shrub-patch\", \"version\": 2, \"shrub\": %s, \"name\": %s, \"category\": %d, \"patch\": %s",
          jsonText(i.version).c_str(), jsonText(now.name).c_str(), now.category, jsonText(patch).c_str());
  if (count) {
    fprintf(f, ", \"lanes\": %s", jsonText(seqs[first]).c_str());
  }
  if (count > 1 || first > 0) {  // (lanes alone is the first sequence)
    fprintf(f, ", \"seqs\": %s", jsonText(shrubfmt::joinSeqs(seqs)).c_str());
  }
  if (!drums.empty()) {
    fprintf(f, ", \"drums\": %s", jsonText(drums).c_str());
  }
  if (!tables.empty()) {
    fprintf(f, ", \"tables\": [%s]", tables.c_str());
  }
  fprintf(f, "}\n");
  return close(f, saved);
}

// ---------------------------------------------------------------------------------------- writing it back ---
// data in pieces: begin (with its length and CRC after), each piece (where it goes before it), commit; what request said
static int put(int d, uint8_t cmd, const Bytes& begin, const Bytes& piece, const Bytes& commit, const Bytes& data, Bytes& r) {
  Bytes args = begin;
  u14((uint32_t)data.size(), args);
  u35(crc32(data.data(), data.size()), args);
  if (int rc = request(d, cmd, args, r)) {
    return rc;
  }
  for (size_t at = 0; at < data.size(); at += CHUNK) {
    args = piece;
    u14((uint32_t)at, args);
    pack7(data.data() + at, std::min<size_t>(CHUNK, data.size() - at), args);
    if (int rc = request(d, cmd, args, r)) {
      return rc;
    }
  }
  return request(d, cmd, commit, r, SLOW);
}

// a slot made to hold a record (empty: its factory preset)
static const char* putSlot(int d, int k, const Bytes& record) {
  return patiently(
      d,
      [&](Bytes& r) {
        return record.empty() ? request(d, SLOT, {SLOT_RESTORE, (uint8_t)k}, r, SLOW)
                              : put(d, SLOT, {SLOT_BEGIN, (uint8_t)k}, {SLOT_DATA}, {SLOT_COMMIT}, record, r);
      },
      [&] {
        Bytes there;
        return !getSlot(d, k, there) && there == record;
      });
}

// a wavetable bank (empty: none): its data, then its header, which makes it good
static const char* putTables(int d, int b, const Bytes& image) {
  return patiently(
      d,
      [&](Bytes& r) {
        if (image.empty()) {
          return request(d, BANK_CLEAR, {(uint8_t)b}, r, SLOW);
        }
        size_t at = SHRUB_BANK_DATA;
        do {
          Bytes args = {(uint8_t)b};
          u35((uint32_t)at, args);
          size_t n = std::min<size_t>(SHRUB_FRAME, image.size() - at);
          pack7(image.data() + at, n, args);
          if (int rc = request(d, BANK_WRITE, args, r, SLOW)) {
            return rc;
          }
          at += n;
        } while (at < image.size());
        Bytes args = {(uint8_t)b};
        pack7(image.data(), SHRUB_BANK_HEAD, args);
        return request(d, BANK_COMMIT, args, r, SLOW);
      },
      [&] {
        Bytes there;
        return !getTables(d, b, there) && there == image;
      });
}

static const char* putDrums(int d, const Bytes& drums) {
  return patiently(
      d, [&](Bytes& r) { return put(d, SYSTEM, {DRUMS_WRITE, BEGIN}, {DRUMS_WRITE, DATA}, {DRUMS_WRITE, COMMIT}, drums, r); },
      [&] {
        Bytes there;
        return !getDrums(d, there) && there == drums;
      });
}

const char* shrub::restore(int d, const std::string& name, std::string& savedFirst, Progress p) {
  static std::string why;
  Bank b, was;
  if (!readBank(name, b, why)) {
    return why.c_str();
  }
  // what it has now, first: to go back to
  if (const char* e = backup(d, savedFirst, p, "before", &was)) {
    return e;
  }
  std::vector<int> todo;
  for (int k = 0; k < SHRUB_SLOTS; k++) {
    if (b.slots[k] != was.slots[k]) {
      todo.push_back(k);
    }
  }
  // the factory presets first: they make room for the others
  std::stable_sort(todo.begin(), todo.end(), [&](int x, int y) { return b.slots[x].empty() > b.slots[y].empty(); });
  uint32_t total = (uint32_t)todo.size() + SHRUB_BANKS * 20, done = 0;
  for (int k : todo) {
    if (const char* e = putSlot(d, k, b.slots[k])) {
      return e;
    }
    p(++done, total);
  }
  for (int k = 0; k < SHRUB_BANKS; k++) {
    if (b.hasTables[k] && b.tables[k] != was.tables[k]) {
      if (const char* e = putTables(d, k, b.tables[k])) {
        return e;
      }
    }
    p(done += 20, total);
  }
  if (!b.map.empty() && b.map != was.map) {
    Bytes args = {MAP_WRITE};
    for (uint16_t v : b.map) {
      u14(v, args);
    }
    const char* e = patiently(
        d, [&](Bytes& r) { return request(d, SYSTEM, args, r, SLOW); },
        [&] {
          std::vector<uint16_t> there;
          return !getMap(d, there) && there == b.map;
        });
    if (e) {
      return e;
    }
  }
  if (!b.drums.empty() && b.drums != was.drums) {
    if (const char* e = putDrums(d, b.drums)) {
      return e;
    }
  }
  hal::log("shrub: %s restored: %u presets changed", name.c_str(), (unsigned)todo.size());
  return 0;
}

// the user wavetables of names that aren't on it
static const char* missing(int d, std::vector<std::string>& names) {
  for (int b = 0; b < SHRUB_BANKS && !names.empty(); b++) {
    Bytes r;  // bank, how many, its name (8), then each one's name (6) and frames
    if (const char* e = ask(d, TABLES, {(uint8_t)b}, r, 10)) {
      return e;
    }
    for (size_t i = 10, k = 0; k < r[1] && i + 8 <= r.size(); k++, i += 8) {
      std::string n((const char*)&r[i], strnlen((const char*)&r[i], 6));
      names.erase(std::remove(names.begin(), names.end(), n), names.end());
    }
  }
  return 0;
}

const char* shrub::play(int d, const std::string& name, std::string& note, Progress p) {
  static std::string why;
  note.clear();
  Patch f;
  if (!readPatch(name, f, why)) {
    return why.c_str();
  }
  Info i;
  if (const char* e = check(d, i)) {
    return e;
  }
  if (const char* e = missing(d, f.tables)) {
    return e;
  }
  Playing now;
  if (const char* e = playing(d, now)) {
    return e;
  }
  Bytes r;
  std::vector<Bytes> ps;
  shrubfmt::pieces(f.patch, ps);
  for (size_t k = 0; k < ps.size(); k++) {
    // the first starts it over (1); all but the last hold it back until the rest is there (2)
    Bytes args = {(uint8_t)((k ? 0 : 1) | (k + 1 < ps.size() ? 2 : 0))};
    pack7(ps[k].data(), ps[k].size(), args);
    if (int rc = request(d, SET_PARAMS, args, r)) {
      return rcText(rc, r);
    }
  }
  Bytes args = {NAME, (uint8_t)(now.preset < SHRUB_SLOTS ? now.preset : 0), (uint8_t)f.category};
  nameBytes(f.name, args);
  if (int rc = request(d, SYSTEM, args, r)) {
    return rcText(rc, r);
  }
  if (!f.seqs.empty()) {
    Bytes seqs[SHRUB_SEQS];
    shrubfmt::splitSeqs(f.seqs, seqs);
    uint32_t filled;
    int current;
    if (const char* e = getFilled(d, filled, current)) {
      return e;
    }
    for (int k = 0; k < SHRUB_SEQS; k++) {  // what it had goes first: they share its room
      if (filled >> k & 1) {
        if (int rc = request(d, SYSTEM, {SEQ_COPY, 1, (uint8_t)k}, r)) {
          return rcText(rc, r);
        }
      }
    }
    for (int k = 0; k < SHRUB_SEQS; k++) {
      if (!seqs[k].empty()) {
        if (int rc = put(d, SYSTEM, {SEQ_WRITE, BEGIN, (uint8_t)k}, {SEQ_WRITE, DATA}, {SEQ_WRITE, COMMIT}, seqs[k], r)) {
          return rcText(rc, r);
        }
        if (r.size() < 2 || r[1] != 1) {
          note = "Not all its sequences fit. ";
        }
      }
      p(k + 1, SHRUB_SEQS);
    }
    request(d, SYSTEM, {SEQ_SELECT, 0}, r);
  }
  if (!f.drums.empty()) {
    if (const char* e = putDrums(d, f.drums)) {
      return e;
    }
  }
  if (!f.tables.empty()) {
    note += std::string("Its wavetable") + (f.tables.size() > 1 ? "s " : " ") + f.tables[0] + (f.tables.size() > 1 ? " and " + f.tables[1] + " aren't" : " isn't") +
            " on the FM-1: it won't sound right.";
  }
  hal::log("shrub: %s on it%s%s", name.c_str(), note.empty() ? "" : ": ", note.c_str());
  return 0;
}

const char* shrub::keep(int d, int slot, std::string& note) {
  note.clear();
  Playing now;
  if (const char* e = playing(d, now)) {
    return e;
  }
  Bytes args = {(uint8_t)slot, (uint8_t)now.category};
  nameBytes(now.name.empty() ? "INIT" : now.name, args);
  Bytes r;
  // (no reply: it isn't known if it went, and what's there may have the same name. Saving it again is harmless)
  const char* e = patiently(
      d,
      [&](Bytes& reply) {
        int rc = request(d, SAVE_PRESET, args, reply, SLOW);
        r = reply;
        return rc;
      },
      [] { return false; });
  if (!e && r.size() > 2 && r[2]) {  // where it went, then what became of its sequences
    note = r[2] == 1 ? "Its sequences were thinned to fit." : "Its sequences didn't fit: only the sound is there.";
  }
  return e;
}
