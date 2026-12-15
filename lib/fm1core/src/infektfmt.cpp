#include "infektfmt.h"

#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <set>

using namespace infektfmt;

#define BIG_SINGLE 524  // a Virus TI single: two blocks of 256, each with its checksum

std::string infektfmt::nameOf(const uint8_t* data) {
  std::string s;
  for (int i = 240; i < 250; i++) {
    s += data[i] >= 32 && data[i] < 127 ? (char)data[i] : ' ';
  }
  while (!s.empty() && s.back() == ' ') {
    s.pop_back();
  }
  return s;
}

uint8_t infektfmt::sum(const uint8_t* f) {
  uint32_t s = 0;
  for (int i = 5; i < 265; i++) {
    s += f[i];
  }
  return s & 0x7F;
}

Bytes infektfmt::single(const uint8_t* data, int prog, int bank) {
  Bytes f = {0xF0, 0x00, 0x20, 0x33, 0x01, 0x00, 0x10, (uint8_t)(bank & 0x7F), (uint8_t)(prog & 0x7F)};
  for (int i = 0; i < INFEKT_PATCH; i++) {
    f.push_back(data[i] & 0x7F);
  }
  f.push_back(sum(f.data()));
  f.push_back(0xF7);
  return f;
}

Bytes infektfmt::extension(const Bytes& x, int prog, int bank) {
  Bytes f = {0xF0, 0x7D, 0x49, 0x58, 0x01, (uint8_t)(bank & 0x7F), (uint8_t)(prog & 0x7F), (uint8_t)x.size()};
  for (uint8_t c : x) {
    f.push_back(c & 0x7F);
  }
  uint32_t s = 0;
  for (size_t i = 4; i < f.size(); i++) {
    s += f[i];
  }
  f.push_back(s & 0x7F);
  f.push_back(0xF7);
  return f;
}

bool infektfmt::parseExtension(const uint8_t* f, uint32_t n, int& bank, int& prog, Bytes& x) {
  if (n < 10 || f[0] != 0xF0 || f[1] != 0x7D || f[2] != 0x49 || f[3] != 0x58 || f[4] < 1 || f[n - 1] != 0xF7 ||
      f[7] > INFEKT_EXT_MAX || n != 10u + f[7]) {
    return false;
  }
  uint32_t s = 0;
  for (uint32_t i = 4; i < n - 2; i++) {
    s += f[i];
  }
  if ((s & 0x7F) != f[n - 2]) {
    return false;
  }
  bank = f[5], prog = f[6];
  x.assign(f + 8, f + 8 + f[7]);
  return true;
}

// ------------------------------------------------------------------------------------------- reading ---
typedef std::vector<Bytes> Frames;

// SysEx in a byte stream: realtime bytes inside are dropped, another status byte ends a message
static Frames framesOfSyx(const Bytes& b) {
  Frames out;
  Bytes cur;
  bool in = false;
  for (uint8_t c : b) {
    if (c == 0xF0) {
      cur = {c};
      in = true;
    } else if (in && c == 0xF7) {
      cur.push_back(c);
      out.push_back(cur);
      in = false;
    } else if (in && c >= 0xF8) {
      continue;
    } else if (in && (c & 0x80)) {
      in = false;
    } else if (in) {
      cur.push_back(c);
    }
  }
  return out;
}

// the F0 events of a standard MIDI file (a message split over F7 continuations joined); false if it's damaged
static bool framesOfMid(const Bytes& b, Frames& out) {
  auto u32 = [&](size_t i) { return (uint32_t)b[i] << 24 | b[i + 1] << 16 | b[i + 2] << 8 | b[i + 3]; };
  if (b.size() < 14 || memcmp(b.data(), "MThd", 4)) {
    return false;
  }
  size_t i = 8 + (size_t)u32(4);
  while (i + 8 <= b.size()) {
    size_t len = u32(i + 4), end = std::min(b.size(), i + 8 + len);
    if (memcmp(&b[i], "MTrk", 4)) {
      i += 8 + len;
      continue;
    }
    size_t j = i + 8;
    uint8_t run = 0;
    Bytes cur;
    bool in = false;
    auto vl = [&](uint32_t& v) {
      v = 0;
      for (int k = 0; k < 4; k++) {
        if (j >= end) {
          return false;
        }
        uint8_t c = b[j++];
        v = v << 7 | (c & 0x7F);
        if (!(c & 0x80)) {
          return true;
        }
      }
      return false;
    };
    uint32_t v;
    while (j < end) {
      if (!vl(v) || j >= end) {  // (the delta time)
        return false;
      }
      uint8_t st = b[j];
      if (st == 0xF0 || st == 0xF7) {
        j++;
        if (!vl(v) || j + v > end) {
          return false;
        }
        if (st == 0xF0) {
          cur = {0xF0};
          in = true;
        }
        if (in) {
          cur.insert(cur.end(), b.begin() + j, b.begin() + j + v);
          if (cur.back() == 0xF7) {
            out.push_back(cur);
            in = false;
          }
        }
        j += v;
      } else if (st == 0xFF) {
        j += 2;
        if (j > end || !vl(v)) {
          return false;
        }
        j += v;
      } else {
        if (st & 0x80) {
          run = st;
          j++;
        } else if (!run) {
          return false;
        }
        j += (run >> 4) == 0xC || (run >> 4) == 0xD ? 1 : 2;
      }
    }
    i += 8 + len;
  }
  return true;
}

static bool virus(const Bytes& f, size_t len) {
  return f.size() == len && f[1] == 0x00 && f[2] == 0x20 && f[3] == 0x33 && f[4] == 0x01 && f[6] == 0x10 &&
         f.back() == 0xF7;
}

// a Virus TI single's first block, as InfeKt's page makes it one of ours: version 7 (loaded as it is), the waves and
// clocks InfeKt doesn't have as the closest it has, and the bytes the TI fills with its own things as InfeKt's init
// patch has them (nothing reads them)
static void fromBig(Bytes& d) {
  d[0] = 7;
  for (int i : {19, 24}) {
    if (d[i] > 64) {
      d[i] = 0;
    }
  }
  for (int i = 128 + 17; i <= 128 + 21; i++) {
    d[i] = std::min<uint8_t>(d[i], 19);
  }
  static const uint8_t RESET[][2] = {{1, 0}, {2, 0}, {156, 1}, {179, 0}, {180, 0}, {181, 64}, {190, 0}, {191, 0}, {250, 0}};
  for (auto& r : RESET) {
    d[r[0]] = r[1];
  }
}

bool infektfmt::parse(const Bytes& b, File& out, std::string& why) {
  out = File();
  Frames frames;
  bool raw = !b.empty() && b[0] != 0xF0 && b.size() % INFEKT_PATCH == 0 &&
             std::all_of(b.begin(), b.end(), [](uint8_t c) { return c < 0x80; });
  if (b.size() >= 4 && !memcmp(b.data(), "MThd", 4)) {
    if (!framesOfMid(b, frames)) {
      why = "It's a damaged MIDI file.";
      return false;
    }
  } else if (raw) {  // bare patches, one after another
    for (size_t k = 0; k < b.size() / INFEKT_PATCH && k < INFEKT_SLOTS; k++) {
      frames.push_back(single(&b[k * INFEKT_PATCH], (int)k));
    }
  } else {
    frames = framesOfSyx(b);
  }
  for (const Bytes& f : frames) {
    out.multi |= f.size() > 9 && f[1] == 0x00 && f[2] == 0x20 && f[3] == 0x33 && f[6] == 0x11;
  }
  std::set<Bytes> seen;
  for (size_t k = 0; k < frames.size(); k++) {
    const Bytes& f = frames[k];
    int eb, ep;
    Bytes x;
    if (parseExtension(f.data(), (uint32_t)f.size(), eb, ep, x)) {
      continue;  // (taken with its single)
    }
    bool big = virus(f, BIG_SINGLE);
    if (!big && !virus(f, INFEKT_SINGLE)) {
      out.other++;
      continue;
    }
    Patch p;
    p.data.assign(f.begin() + 9, f.begin() + 9 + INFEKT_PATCH);
    if (out.multi) {  // (a multi's parts that play the same sound: once)
      if (seen.count(p.data)) {
        continue;
      }
      seen.insert(p.data);
    }
    uint8_t s = sum(f.data());
    p.sumBad = s != f[265] && ((s + 0x54) & 0x7F) != f[265];
    if (p.sumBad && !std::all_of(p.data.begin(), p.data.end(), [](uint8_t c) { return c < 0x80; })) {
      out.damaged++;
      continue;
    }
    p.bank = f[7], p.prog = f[8], p.big = big;
    if (big) {
      fromBig(p.data);
    } else if (k + 1 < frames.size() &&
               parseExtension(frames[k + 1].data(), (uint32_t)frames[k + 1].size(), eb, ep, x) && eb == p.bank &&
               ep == p.prog) {
      p.ext = x;
    }
    p.name = nameOf(p.data.data());
    out.patches.push_back(p);
  }
  if (out.patches.empty()) {
    why = out.damaged      ? "Its patches are damaged."
          : frames.empty() ? "There's no SysEx in it."
                           : "There are no Virus or InfeKt patches in it.";
    return false;
  }
  return true;
}

Bytes infektfmt::syx(const std::vector<Patch>& patches) {
  Bytes out;
  for (const Patch& p : patches) {
    Bytes f = single(p.data.data(), p.prog, p.bank);
    out.insert(out.end(), f.begin(), f.end());
    if (!p.ext.empty()) {
      f = extension(p.ext, p.prog, p.bank);
      out.insert(out.end(), f.begin(), f.end());
    }
  }
  return out;
}

bool infektfmt::backup(const File& f, std::vector<const Patch*> banks[INFEKT_BANKS], std::string& why) {
  for (int b = 0; b < INFEKT_BANKS; b++) {
    banks[b].clear();
  }
  why = "It isn't a backup of InfeKt's banks: its patches don't say where they go.";
  if (f.multi || f.patches.empty()) {
    return false;
  }
  std::set<int> seen;
  for (const Patch& p : f.patches) {
    int b = p.bank - 3;
    if (b < 0 || b >= INFEKT_BANKS || p.big) {
      return false;
    }
    if (!seen.insert(b * INFEKT_SLOTS + p.prog).second) {
      why = "It's damaged: it has " + slotName(b, p.prog) + " twice.";
      return false;
    }
    banks[b].push_back(&p);
  }
  for (int b = 0; b < INFEKT_BANKS; b++) {
    std::sort(banks[b].begin(), banks[b].end(), [](const Patch* x, const Patch* y) { return x->prog < y->prog; });
  }
  return true;
}

std::string infektfmt::slotName(int bank, int slot) {
  char s[8];
  snprintf(s, sizeof s, "%c%03d", letter(bank), slot % 1000 + 1);
  return s;
}

// --------------------------------------------------------------------------------------- the protocol ---
Bytes infektfmt::message(uint8_t cmd, const Bytes& args) {
  Bytes m = {0xF0, 0x7D, 0x42, 0x55, cmd};
  for (uint8_t a : args) {
    m.push_back(a & 0x7F);
  }
  m.push_back(0xF7);
  return m;
}

bool infektfmt::reply(const uint8_t* f, uint32_t n, uint8_t& cmd, Bytes& args) {
  if (n < 6 || f[0] != 0xF0 || f[1] != 0x7D || f[2] != 0x42 || f[3] != 0x55 || f[n - 1] != 0xF7) {
    return false;
  }
  cmd = f[4];
  args.assign(f + 5, f + n - 1);
  return true;
}

bool infektfmt::names(const Bytes& a, int& bank, int& part, std::vector<std::string>& out) {
  out.clear();
  if (a.size() < 3 || a[2] != 0 || a[1] > 3 || a.size() < 3 + 32 * 11) {
    return false;
  }
  bank = a[0], part = a[1];
  for (int k = 0; k < 32; k++) {
    const uint8_t* e = &a[3 + k * 11];
    if (!e[0]) {
      out.push_back("");
      continue;
    }
    std::string s;
    for (int i = 1; i <= 10; i++) {
      s += e[i] >= 32 && e[i] < 127 ? (char)e[i] : ' ';
    }
    while (!s.empty() && s.back() == ' ') {
      s.pop_back();
    }
    out.push_back(s.empty() ? "(no name)" : s);
  }
  return true;
}

std::string infektfmt::fileName(const std::string& patch) {
  std::string s;
  for (char c : patch) {
    s += strchr("\\/:*?\"<>|.", c) || (unsigned char)c < 0x20 || (unsigned char)c > 0x7E ? '_' : c;
  }
  while (!s.empty() && s.back() == ' ') {
    s.pop_back();
  }
  size_t at = s.find_first_not_of(' ');
  s.erase(0, at == std::string::npos ? s.size() : at);
  return s.empty() ? "patch" : s;
}
