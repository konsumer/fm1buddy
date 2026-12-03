#include "mdj.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include <algorithm>
#include <map>
#include <set>

#include "catalog.h"
#include "fm1.h"
#include "hal.h"
#include "midi.h"

using namespace mdj;

std::atomic<bool> mdj::cancel{false};

// ------------------------------------------------------------------------------------- is it there ---
bool mdj::is(int d) {
  midi::Dev v;
  return midi::dev(d, v) && fm1::candidate(d) && strcasestr(v.name, "mdj");
}

// "FM-1_15003700": 0.37.00, after 150
std::string mdj::version(int d) {
  const Fm1Id* id = fm1::known(d);
  if (!id || id->ota() || id->version < 15000000 || id->version > 15099999) {
    return "";
  }
  char s[12];
  snprintf(s, sizeof s, "%u.%02u", (unsigned)(id->version / 10000 % 100), (unsigned)(id->version / 100 % 100));
  return s;
}

bool mdj::package(const char* path) {
  const char* base = strrchr(path, '/');
  return strncasecmp(base ? base + 1 : path, "mdj", 3) == 0;
}

bool mdj::there() {
  for (int d = 0; d < MIDI_TOUCH; d++) {
    if (is(d)) {
      return true;
    }
  }
  struct stat st;
  for (const char* at : {MDJ_INDEX, MDJ_DIR}) {
    std::string p = catalog::path(at);
    if (!p.empty() && !stat(p.c_str(), &st)) {
      return true;
    }
  }
  return false;
}

// ------------------------------------------------------------------------------------------- files ---
static bool ends(const std::string& s, const char* e) {
  size_t n = strlen(e);
  return s.size() > n && !strcasecmp(s.c_str() + s.size() - n, e);
}

static std::string pathOf(const File& f) {
  return catalog::path(f.dir + "/" + f.name);
}

static bool readText(const std::string& p, std::string& out) {
  out.clear();
  FILE* f = fopen(p.c_str(), "rb");
  if (!f) {
    return false;
  }
  char b[512];
  for (size_t n; out.size() < 65536 && (n = fread(b, 1, sizeof b, f));) {
    out.append(b, n);
  }
  fclose(f);
  return true;
}

// whole, or the file that was there stays
static bool writeFile(const std::string& p, const void* d, size_t n) {
  std::string part = p + ".part";
  FILE* f = fopen(part.c_str(), "wb");
  if (!f) {
    return false;
  }
  bool ok = fwrite(d, 1, n, f) == n;
  ok &= !fclose(f);
  if (!ok) {
    remove(part.c_str());
    return false;
  }
  remove(p.c_str());
  return !rename(part.c_str(), p.c_str());
}

static bool writeText(const std::string& p, const std::string& s) {
  struct stat st;
  if (s.empty()) {  // (none of it: no file)
    return stat(p.c_str(), &st) || !remove(p.c_str());
  }
  return writeFile(p, s.data(), s.size());
}

std::vector<File> mdj::list() {
  std::vector<File> out;
  if (!hal::sd()) {
    return out;
  }
  struct Found {
    std::vector<File>* out;
    std::set<std::string> waves, zooms;
    const char* dir;
  };
  for (const char* dir : {MDJ_DIR, ""}) {
    Found f = {&out, {}, {}, dir};
    size_t from = out.size();
    hal::listDir(
        catalog::path(*dir ? dir : "/").c_str(),
        [](const char* name, uint32_t size, uint32_t, bool folder, void* arg) {
          Found& f = *(Found*)arg;
          std::string n = name;
          if (folder || n[0] == '.') {
            return;
          }
          if (ends(n, ".wave") && size == MDJ_COLS * 3) {
            f.waves.insert(n.substr(0, n.size() - 5));
          } else if (ends(n, ".wvz") && size > 16) {
            f.zooms.insert(n.substr(0, n.size() - 4));
          } else if (ends(n, ".wav") || ends(n, ".mp3")) {
            f.out->push_back({n, f.dir, size, ends(n, ".wav"), false, {}, 0});
          }
        },
        &f);
    for (size_t i = from; i < out.size(); i++) {
      out[i].ready = f.waves.count(out[i].name) && f.zooms.count(out[i].name);
    }
  }
  std::string text;
  std::map<std::string, mdjfmt::Entry> idx;
  if (readText(catalog::path(MDJ_INDEX), text)) {
    for (auto& e : mdjfmt::readIndex(text)) {
      idx[e.file] = e;
    }
  }
  for (File& f : out) {
    auto e = idx.find(mdjfmt::fold(f.name, MDJ_NAME));
    if (e != idx.end()) {
      f.track = e->second.track;
      f.seconds = e->second.seconds;
    }
  }
  std::sort(out.begin(), out.end(), [](const File& a, const File& b) {
    int c = strcasecmp(a.name.c_str(), b.name.c_str());
    return c ? c < 0 : a.dir < b.dir;
  });
  return out;
}

void mdj::details(File& f) {
  std::string t;
  if (readText(pathOf(f) + ".meta", t)) {
    mdjfmt::readMeta(t, f.track);
  }
  if (readText(pathOf(f) + ".txt", t)) {
    mdjfmt::readTxt(t, f.track);
  }
}

// how many columns its .wvz has (0: none)
static uint32_t wvzCols(const File& f) {
  FILE* z = fopen((pathOf(f) + ".wvz").c_str(), "rb");
  uint8_t h[16];
  uint32_t n = 0;
  if (z && fread(h, 1, 16, z) == 16 && !memcmp(h, "FWZ1", 4)) {
    n = h[8] | h[9] << 8 | h[10] << 16 | (uint32_t)h[11] << 24;
    fseek(z, 0, SEEK_END);
    n = (uint64_t)ftell(z) == 16 + 3ull * n ? n : 0;  // (all of it)
  }
  if (z) {
    fclose(z);
  }
  return n;
}

static const char* writeIndex(std::vector<File>& files) {
  std::vector<std::string> lines;
  for (File& f : files) {
    if (f.ready) {
      lines.push_back(mdjfmt::idxLine(f.name, f.track, f.seconds));
    }
  }
  std::string s = mdjfmt::index(lines);
  return writeText(catalog::path(MDJ_INDEX), s) ? 0 : "Can't write to the SD card.";
}

static uint64_t doneBytes, allBytes;
static uint32_t fileSize;
static void (*report)(uint32_t, uint32_t);

static bool step(uint32_t d, uint32_t t) {
  // (in KB: a card of tracks is past 32 bits)
  uint64_t now = doneBytes + (uint64_t)fileSize * d / (t ? t : 1);
  report((uint32_t)(now >> 10), (uint32_t)(allBytes >> 10) + 1);
  static uint32_t idled;  // (not each time: it waits a tick)
  if (hal::millis() - idled > 100) {
    hal::idle();
    idled = hal::millis();
  }
  return !cancel;
}

const char* mdj::prepare(const std::string& only, int& made, std::string& bad, void (*progress)(uint32_t, uint32_t),
                         void (*at)(const std::string&)) {
  made = 0;
  bad.clear();
  cancel = false;
  report = progress;
  if (!hal::sd()) {
    return "No SD card.";
  }
  std::vector<File> files = list();
  // what each has, and which need their waveforms: no .wvz, or one for a sound of another length (the .wav was replaced)
  std::vector<bool> todo(files.size());
  doneBytes = allBytes = 0;
  std::string why;
  for (size_t i = 0; i < files.size(); i++) {
    File& f = files[i];
    details(f);
    uint32_t cols = wvzCols(f);
    f.ready = f.ready && cols;
    bool mine = only == f.dir + "/" + f.name;
    if (f.wav) {
      todo[i] = only.empty() ? !f.ready : mine;
      FILE* w = f.ready && only.empty() ? fopen(pathOf(f).c_str(), "rb") : 0;
      if (w) {
        mdjfmt::Wav wav;
        if (mdjfmt::openWav(w, wav, why) && mdjfmt::zoomCols(wav) != cols) {
          todo[i] = true;
          f.track = {};  // (nothing of the old one's)
        }
        fclose(w);
      }
    }
    if (cols) {
      f.seconds = cols / MDJ_CPS;
    }
    allBytes += todo[i] ? f.size : 0;
    hal::idle();
  }
  for (size_t i = 0; i < files.size() && !cancel; i++) {
    File& f = files[i];
    if (!todo[i]) {
      continue;
    }
    at(f.name);
    fileSize = f.size;
    FILE* w = fopen(pathOf(f).c_str(), "rb");
    mdjfmt::Wav wav;
    mdjfmt::Analysis a;
    // a tempo it already has (from Mixxx, or set here) is kept
    bool tempo = !only.empty() || f.track.bpm <= 0;
    why = "can't read it";
    uint32_t began = hal::millis();
    bool ok = w && mdjfmt::openWav(w, wav, why) && mdjfmt::analyse(w, wav, tempo, a, step, why);
    if (w) {
      fclose(w);
    }
    if (cancel) {
      break;
    }
    doneBytes += f.size;
    if (!ok) {
      hal::log("mdj: %s: %s", f.name.c_str(), why.c_str());
      bad += (bad.empty() ? "" : ", ") + f.name + " (" + why + ")";
      continue;
    }
    if (tempo) {
      f.track.bpm = a.bpm;
      f.track.first = a.first;
    }
    if (f.track.key.empty() || !only.empty()) {
      f.track.key = a.key;
    }
    f.track.artist = f.track.artist.empty() ? wav.artist : f.track.artist;
    f.track.title = f.track.title.empty() ? wav.title : f.track.title;
    mdjfmt::fromName(f.name, f.track);
    f.seconds = a.seconds;
    std::string p = pathOf(f);
    if (!writeText(p + ".meta", mdjfmt::meta(f.track)) || !writeText(p + ".txt", mdjfmt::txt(f.track)) ||
        !writeFile(p + ".wave", a.wave.data(), a.wave.size()) || !writeFile(p + ".wvz", a.wvz.data(), a.wvz.size())) {
      return "Can't write to the SD card: is it full?";
    }
    f.ready = true;
    made++;
    hal::log("mdj: %s: %.3f BPM, first beat %.3f, key %s, in %.1f s", f.name.c_str(), f.track.bpm, f.track.first, f.track.key.c_str(),
             (hal::millis() - began) / 1000.0);
  }
  return writeIndex(files);
}

const char* mdj::save(const File& f) {
  std::string p = pathOf(f);
  if (!writeText(p + ".meta", mdjfmt::meta(f.track)) || !writeText(p + ".txt", mdjfmt::txt(f.track))) {
    return "Can't write to the SD card.";
  }
  std::vector<File> files = list();  // (the rest as the index has them)
  for (File& x : files) {
    if (x.name == f.name && x.dir == f.dir) {
      x.track = f.track;
      x.seconds = f.seconds;
    }
  }
  return writeIndex(files);
}
