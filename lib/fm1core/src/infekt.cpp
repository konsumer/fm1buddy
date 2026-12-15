#include "infekt.h"

#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include <algorithm>
#include <chrono>
#include <functional>
#include <set>
#include <thread>

#include "catalog.h"
#include "hal.h"
#include "memory.h"
#include "midi.h"

using namespace infektfmt;

enum { HELLO = 0x01,
       ARM = 0x02,  // bank, how many (2): the singles that follow go into it
       END = 0x03,  // the armed bank written to its flash
       DUMP = 0x05,
       NAMES = 0x07,
       R_HELLO = 0x41,
       R_ARM = 0x42,
       R_END = 0x43,
       R_SINGLE = 0x50,  // slot, status, where
       R_EXT = 0x51,
       R_DUMP = 0x53,  // bank, slot, status, flags
       R_NAMES = 0x54 };

#define ACK_MS 5000   // as InfeKt's page waits
#define END_MS 15000  // the flash written
#define FILE_MAX 0x40000
#define STOPPED "The FM-1 stopped answering: keep it plugged in and try again."

// ------------------------------------------------------------------------------------------- talking ---
// the SysEx messages in what was captured
static std::vector<Bytes> split(const Bytes& all) {
  std::vector<Bytes> out;
  for (size_t i = 0; i < all.size();) {
    auto end = std::find(all.begin() + i, all.end(), 0xF7);
    if (end == all.end()) {
      break;
    }
    out.emplace_back(all.begin() + i, end + 1);
    i = end + 1 - all.begin();
  }
  return out;
}

typedef std::function<bool(uint8_t cmd, const Bytes& args)> Match;

// msg to device d, until a reply of its own protocol that match takes (its arguments into args, and every message
// before it into before); twice, a message lost. False if none came
static bool ask(int d, const Bytes& msg, Match match, Bytes& args, uint32_t ms = ACK_MS,
                std::vector<Bytes>* before = 0) {
  for (int t = 0; t < 2; t++) {
    midi::capture(d, true);
    bool got = false;
    if (midi::sendWait(d, msg.data(), (uint32_t)msg.size(), 500)) {
      Bytes all;
      for (uint32_t start = hal::millis(); !got && hal::millis() - start < ms;) {
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        midi::captured(d, all);
        std::vector<Bytes> ms = split(all);
        for (size_t k = 0; k < ms.size() && !got; k++) {
          uint8_t cmd;
          if (reply(ms[k].data(), (uint32_t)ms[k].size(), cmd, args) && match(cmd, args)) {
            got = true;
            if (before) {
              before->assign(ms.begin(), ms.begin() + k);
            }
          }
        }
      }
    }
    midi::capture(d, false);
    if (got) {
      return true;
    }
  }
  return false;
}

const char* infekt::info(int d, int& version, Layout* layout, int tries) {
  version = 0;
  Bytes a;
  for (int t = 0; t < tries; t++) {
    if (ask(d, message(HELLO), [](uint8_t c, const Bytes& a) { return c == R_HELLO && !a.empty(); }, a, 800)) {
      version = a[0];
      if (layout) {
        *layout = Layout();
        if (a.size() >= 2 && a[1] == 4) {  // the SMK-37 Elite: A-D, B its factory bank (as its own page reads it)
          layout->banks = 4, layout->readOnly = 1;
        }
      }
      return 0;
    }
  }
  return "The FM-1 didn't answer (is it running InfeKt?).";
}

static const char* check(int d, infekt::Layout* layout = 0) {
  int v;
  if (const char* e = infekt::info(d, v, layout)) {
    return e;
  }
  return v < INFEKT_PROTOCOL ? "The FM-1's InfeKt is too old for this: update it (Firmware, the Hub has it)." : 0;
}

const char* infekt::names(int d, int bank, std::vector<std::string>& out) {
  out.assign(INFEKT_SLOTS, "");
  bool have[4] = {};
  std::vector<Bytes> before;
  Bytes a;
  // its four parts come one after another: the last is the reply, the others before it
  auto last = [&](uint8_t c, const Bytes& a) { return c == R_NAMES && a.size() >= 3 && a[0] == bank && (a[1] == 3 || a[2]); };
  if (!ask(d, message(NAMES, {(uint8_t)bank}), last, a, ACK_MS, &before)) {
    return STOPPED;
  }
  if (a[2]) {
    return "The FM-1 doesn't have that bank.";
  }
  before.push_back(message(R_NAMES, a));
  for (const Bytes& m : before) {
    uint8_t c;
    Bytes args;
    int b, part;
    std::vector<std::string> some;
    if (reply(m.data(), (uint32_t)m.size(), c, args) && c == R_NAMES && infektfmt::names(args, b, part, some) && b == bank) {
      std::copy(some.begin(), some.end(), out.begin() + part * 32);
      have[part] = true;
    }
  }
  return have[0] && have[1] && have[2] && have[3] ? 0 : "The FM-1's names didn't all come: try again.";
}

// one patch (bank 0..5, or INFEKT_EDIT): false in had if the slot is empty
static const char* dump(int d, int bank, int slot, Patch& out, bool& had) {
  std::vector<Bytes> before;
  Bytes a;
  auto match = [&](uint8_t c, const Bytes& a) { return c == R_DUMP && a.size() >= 4 && a[0] == bank && a[1] == (slot & 0x7F); };
  if (!ask(d, message(DUMP, {(uint8_t)bank, (uint8_t)slot}), match, a, ACK_MS, &before)) {
    return STOPPED;
  }
  had = a[2] == 0;
  if (a[2] == 1) {
    return 0;
  }
  if (a[2]) {
    return "The FM-1 doesn't have that slot.";
  }
  File f;
  std::string why;
  Bytes all;
  for (const Bytes& m : before) {
    all.insert(all.end(), m.begin(), m.end());
  }
  if (!parse(all, f, why) || f.patches.size() != 1 || f.patches[0].sumBad || f.patches[0].big) {
    return "The FM-1's patch didn't read right: try again.";
  }
  out = f.patches[0];
  return 0;
}

// --------------------------------------------------------------------------------------------- files ---
std::vector<std::string> infekt::files() {
  std::vector<std::string> out;
  std::string dir = catalog::path(INFEKT_DIR);
  if (DIR* d = dir.empty() ? 0 : opendir(dir.c_str())) {
    while (dirent* e = readdir(d)) {
      std::string n = e->d_name;
      const char* x = strrchr(n.c_str(), '.');
      if (n[0] != '.' && x && (!strcasecmp(x, ".syx") || !strcasecmp(x, ".mid") || !strcasecmp(x, ".midi"))) {
        out.push_back(n);
      }
    }
    closedir(d);
  }
  std::sort(out.begin(), out.end(),
            [](const std::string& a, const std::string& b) { return strcasecmp(a.c_str(), b.c_str()) < 0; });
  return out;
}

bool infekt::read(const std::string& name, File& out, std::string& why) {
  out = File();
  why = "Can't read it from the SD card.";
  FILE* f = fopen(catalog::path(std::string(INFEKT_DIR "/") + name).c_str(), "rb");
  if (!f) {
    return false;
  }
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  if (n <= 0 || n > FILE_MAX || !roomFor((size_t)n * 3)) {  // (it, and the patches in it)
    fclose(f);
    if (n > 0) {
      why = "It's too big for this board.";
    }
    return false;
  }
  Bytes b((size_t)n);
  bool ok = fread(b.data(), 1, b.size(), f) == b.size();
  fclose(f);
  return ok && parse(b, out, why);
}

std::string infekt::summary(const File& f) {
  std::vector<const Patch*> banks[INFEKT_BANKS];
  std::string why, s;
  size_t n = f.patches.size();
  std::string count = std::to_string(n) + (n == 1 ? " patch" : " patches");
  if (infektfmt::backup(f, banks, why)) {
    for (int b = 0; b < INFEKT_BANKS; b++) {
      if (!banks[b].empty()) {
        s += std::string(s.empty() ? "" : ", ") + letter(b);
      }
    }
    s = "A backup of bank" + std::string(s.size() > 1 ? "s " : " ") + s + ": " + count + ".";
  } else {
    s = count + ".";
    int big = (int)std::count_if(f.patches.begin(), f.patches.end(), [](const Patch& p) { return p.big; });
    if (big) {
      s += " " + std::to_string(big) + " from a Virus TI: what InfeKt can't play of those is left out.";
    }
  }
  if (f.damaged) {
    s += " " + std::to_string(f.damaged) + " damaged, left out.";
  }
  return s;
}

std::vector<int> infekt::slots(const File& f) {
  std::vector<int> out;
  std::set<int> seen;
  bool own = true;
  for (const Patch& p : f.patches) {
    own = own && p.prog < INFEKT_SLOTS && seen.insert(p.prog).second;
  }
  for (size_t k = 0; k < f.patches.size(); k++) {
    out.push_back(own ? f.patches[k].prog : k < INFEKT_SLOTS ? (int)k
                                                             : -1);
  }
  return out;
}

// a new file in /infekt, its name into saved: the first of name(1), name(2), ... that isn't there
static const char* write(std::function<std::string(int)> name, const Bytes& data, std::string& saved) {
  std::string dir = catalog::path(INFEKT_DIR);
  if (dir.empty()) {
    return "No SD card.";
  }
  mkdir(dir.c_str(), 0777);
  struct stat st;
  int n = 1;
  while (n < 10000 && !stat((dir + "/" + name(n)).c_str(), &st)) {
    n++;
  }
  saved = name(n);
  std::string path = dir + "/" + saved;
  FILE* f = fopen(path.c_str(), "wb");
  bool ok = f && fwrite(data.data(), 1, data.size(), f) == data.size();
  ok = f && !fclose(f) && ok;
  if (!ok) {
    remove(path.c_str());
    return "Can't write it to the SD card.";
  }
  return 0;
}

// ---------------------------------------------------------------------------------------------- jobs ---
const char* infekt::backup(int d, std::string& saved, Progress p, const char* prefix) {
  saved.clear();
  Layout L;
  if (const char* e = check(d, &L)) {
    return e;
  }
  std::vector<std::string> list[INFEKT_BANKS];
  uint32_t total = 0, done = 0;
  for (int b = 0; b < INFEKT_BANKS; b++) {
    if (!L.writable(b)) {  // (a factory bank: nothing of the user's, and it can't be restored)
      list[b].assign(INFEKT_SLOTS, "");
      continue;
    }
    if (const char* e = names(d, b, list[b])) {
      return e;
    }
    total += (uint32_t)std::count_if(list[b].begin(), list[b].end(), [](const std::string& s) { return !s.empty(); });
  }
  std::vector<Patch> all;
  for (int b = 0; b < INFEKT_BANKS; b++) {
    for (int k = 0; k < INFEKT_SLOTS; k++) {
      if (list[b][k].empty()) {
        continue;
      }
      Patch one;
      bool had;
      if (const char* e = dump(d, b, k, one, had)) {
        return e;
      }
      if (had) {  // (as a backup has it: its place in its bank byte and program)
        one.bank = bankByte(b), one.prog = k;
        all.push_back(one);
      }
      if (p) {
        p(++done, total);
      }
    }
  }
  if (all.empty()) {
    hal::log("infekt: its banks are empty");
    return 0;
  }
  std::string pre = prefix;
  if (const char* e = write([&](int n) { return pre + "-" + std::to_string(n) + ".syx"; }, syx(all), saved)) {
    return e;
  }
  hal::log("infekt: %s: %u patches", saved.c_str(), (unsigned)all.size());
  return 0;
}

// patches into bank b, each into its slot (as InfeKt's page writes them: the singles, then their extensions, then the
// flash written once). done and total: the progress
static const char* upload(int d, int b, const std::vector<std::pair<int, const Patch*>>& todo, infekt::Progress p,
                          uint32_t& done, uint32_t total) {
  Bytes a;
  uint32_t n = (uint32_t)todo.size();
  if (!ask(d, message(ARM, {(uint8_t)b, (uint8_t)(n >> 7), (uint8_t)n}), [](uint8_t c, const Bytes&) { return c == R_ARM; }, a)) {
    return STOPPED;
  }
  if (a.size() < 2 || a[1]) {
    return "The FM-1 wouldn't take a bank.";
  }
  const char* err = 0;
  for (auto& [slot, pt] : todo) {
    int s = slot;
    if (!ask(d, single(pt->data.data(), s), [s](uint8_t c, const Bytes& a) { return c == R_SINGLE && a.size() >= 2 && a[0] == s; }, a)) {
      err = STOPPED;
      break;
    }
    if (a[1]) {
      hal::log("infekt: %s: status %u", slotName(b, s).c_str(), a[1]);
      err = a[1] == 3 ? "The FM-1's flash didn't take it." : "The FM-1 didn't take a patch.";
      break;
    }
    if (p) {
      p(++done, total);
    }
  }
  for (size_t k = 0; !err && k < todo.size(); k++) {
    int s = todo[k].first;
    if (!todo[k].second->ext.empty() &&
        !ask(d, extension(todo[k].second->ext, s, 0), [s](uint8_t c, const Bytes& a) { return c == R_EXT && a.size() >= 2 && a[0] == s; }, a)) {
      err = STOPPED;
    }
  }
  // the end, even after a fault: what came is written (or what's there stays)
  if (!ask(d, message(END), [](uint8_t c, const Bytes&) { return c == R_END; }, a, END_MS)) {
    return err ? err : STOPPED;
  }
  if (!err && a.size() >= 4 && a[3] == 3) {
    err = "The FM-1's flash didn't take it.";
  }
  if (!err) {
    hal::log("infekt: bank %c: %u written", letter(b), a.size() >= 3 ? (unsigned)(a[1] << 7 | a[2]) : 0u);
  }
  return err;
}

const char* infekt::restore(int d, const std::string& name, std::string& savedFirst, std::string& note, Progress p) {
  static std::string why;
  note.clear();
  File f;
  std::vector<const Patch*> banks[INFEKT_BANKS];
  if (!read(name, f, why) || !infektfmt::backup(f, banks, why)) {
    return why.c_str();
  }
  Layout L;
  if (const char* e = check(d, &L)) {
    return e;
  }
  uint32_t total = 0;
  std::string skipped;
  for (int b = 0; b < INFEKT_BANKS; b++) {
    if (!banks[b].empty() && !L.writable(b)) {
      skipped += std::string(skipped.empty() ? "" : ", ") + letter(b);
      banks[b].clear();
    }
    total += (uint32_t)banks[b].size();
  }
  if (!total) {
    return "None of its banks can be written on the FM-1.";
  }
  if (!skipped.empty()) {
    note = "Bank" + std::string(skipped.size() > 1 ? "s " : " ") + skipped + " left out: the FM-1 can't write " +
           (skipped.size() > 1 ? "them." : "it.");
  }
  if (const char* e = backup(d, savedFirst, p, "before")) {
    return e;
  }
  uint32_t done = 0;
  for (int b = 0; b < INFEKT_BANKS; b++) {
    std::vector<std::pair<int, const Patch*>> todo;
    for (const Patch* pt : banks[b]) {
      todo.push_back({pt->prog, pt});
    }
    if (!todo.empty()) {
      if (const char* e = upload(d, b, todo, p, done, total)) {
        return e;
      }
    }
  }
  hal::log("infekt: %s restored", name.c_str());
  return 0;
}

const char* infekt::load(int d, const std::string& name, int bank, std::string& savedFirst, Progress p) {
  static std::string why;
  File f;
  if (!read(name, f, why)) {
    return why.c_str();
  }
  Layout L;
  if (const char* e = check(d, &L)) {
    return e;
  }
  if (!L.writable(bank)) {
    return bank == L.readOnly ? "That's the factory bank: it can't be written." : "The FM-1 has no such bank.";
  }
  if (const char* e = backup(d, savedFirst, p, "before")) {
    return e;
  }
  std::vector<int> where = slots(f);
  std::vector<std::pair<int, const Patch*>> todo;
  for (size_t k = 0; k < f.patches.size(); k++) {
    if (where[k] >= 0) {
      todo.push_back({where[k], &f.patches[k]});
    }
  }
  uint32_t done = 0;
  if (const char* e = upload(d, bank, todo, p, done, (uint32_t)todo.size())) {
    return e;
  }
  hal::log("infekt: %s into bank %c", name.c_str(), letter(bank));
  return 0;
}

const char* infekt::play(int d, const std::string& name, int k) {
  static std::string why;
  File f;
  if (!read(name, f, why)) {
    return why.c_str();
  }
  if (k < 0 || k >= (int)f.patches.size()) {
    return "It hasn't that patch.";
  }
  if (const char* e = check(d)) {
    return e;
  }
  // not armed, a single goes to the sound it plays; its extension right after it, to the same
  const Patch& pt = f.patches[k];
  Bytes a;
  int s = pt.prog & 0x7F;
  if (!ask(d, single(pt.data.data(), s), [s](uint8_t c, const Bytes& a) { return c == R_SINGLE && a.size() >= 2 && a[0] == s; }, a)) {
    return STOPPED;
  }
  if (a[1]) {
    return "The FM-1 didn't take it.";
  }
  if (!pt.ext.empty() &&
      !ask(d, extension(pt.ext, s, 0), [s](uint8_t c, const Bytes& a) { return c == R_EXT && a.size() >= 2 && a[0] == s; }, a)) {
    return STOPPED;
  }
  hal::log("infekt: playing %s", pt.name.c_str());
  return 0;
}

const char* infekt::save(int d, std::string& saved) {
  if (const char* e = check(d)) {
    return e;
  }
  Patch pt;
  bool had;
  if (const char* e = dump(d, INFEKT_EDIT, 0, pt, had)) {
    return e;
  }
  if (!had) {
    return "The FM-1 didn't send its sound.";
  }
  pt.bank = 0, pt.prog = 0;  // (as InfeKt's page saves it)
  std::string base = fileName(pt.name);
  return write([&](int n) { return base + (n > 1 ? " " + std::to_string(n) : "") + ".syx"; }, syx({pt}), saved);
}
