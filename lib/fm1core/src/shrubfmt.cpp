#include "shrubfmt.h"

#include <stdlib.h>
#include <string.h>

#include <algorithm>

#include "sloopfmt.h"

#define HEAD 18  // a record's version, category and name
#define TABLE_A 316
#define TABLE_B 317

const char* const shrubfmt::CATEGORIES[SHRUB_CATEGORIES] = {"BASS", "LEAD", "MISC", "PAD", "PLUCK", "SEQ", "SYNTH"};

static uint32_t le32(const uint8_t* p) {
  return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

// text of up to n characters, to its 0
static std::string text(const uint8_t* p, size_t n) {
  std::string s;
  for (size_t i = 0; i < n && p[i]; i++) {
    s += p[i] >= 0x20 && p[i] < 0x7F ? (char)p[i] : '?';
  }
  return s;
}

bool shrubfmt::record(const std::vector<uint8_t>& r, std::string& name, int& category) {
  if (r.size() < HEAD || r.size() > SHRUB_RECORD_MAX || r[0] < 1 || r[0] > 4) {
    return false;
  }
  static const uint8_t OLD[] = {0, 6, 3, 5};  // versions 1 and 2 had four categories
  category = r[0] >= 3 ? std::min<int>(r[1], SHRUB_CATEGORIES - 1) : OLD[r[1] & 3];
  name = text(&r[2], 16);
  if (r[0] == 1) {
    return true;
  }
  if (r.size() < HEAD + 2) {
    return false;
  }
  size_t at = HEAD + 2 + (r[HEAD] | r[HEAD + 1] << 8);
  if (at > r.size()) {
    return false;
  }
  return r[0] < 4 || (at + 2 <= r.size() && at + 2 + (r[at] | r[at + 1] << 8) <= r.size());
}

// fn(parameter, where the record is, its length, where its value is) for each of a patch's records; false if one runs
// past the end
template <typename F>
static bool records(const std::vector<uint8_t>& p, F fn) {
  size_t i = 0;
  while (i + 2 <= p.size()) {
    int param = p[i];
    size_t n = 2 + p[i + 1], value = i + 2;
    if (i + n > p.size()) {
      return false;
    }
    if (param == 255 && n > 2) {
      param += p[value++];
    }
    fn(param, i, n, value);
    i += n;
  }
  return i == p.size();
}

bool shrubfmt::pieces(const std::vector<uint8_t>& patch, std::vector<std::vector<uint8_t>>& out) {
  out.assign(1, {});  // (an empty patch is one empty piece: the sound it starts from)
  bool fits = true;
  bool ok = records(patch, [&](int, size_t at, size_t n, size_t) {
    fits = fits && n <= SHRUB_FRAME;
    if (out.back().size() + n > SHRUB_FRAME) {
      out.push_back({});
    }
    out.back().insert(out.back().end(), patch.begin() + at, patch.begin() + at + n);
  });
  return ok && fits;
}

std::vector<std::string> shrubfmt::tables(const std::vector<uint8_t>& patch) {
  std::vector<std::string> out;
  records(patch, [&](int param, size_t at, size_t n, size_t value) {
    if (param == TABLE_A || param == TABLE_B) {
      std::string s = text(patch.data() + value, at + n - value);
      if (!s.empty() && std::find(out.begin(), out.end(), s) == out.end()) {
        out.push_back(s);
      }
    }
  });
  return out;
}

bool shrubfmt::splitSeqs(const std::vector<uint8_t>& in, std::vector<uint8_t> out[SHRUB_SEQS]) {
  for (int k = 0; k < SHRUB_SEQS; k++) {
    out[k].clear();
  }
  if (in.empty()) {
    return true;
  }
  if (in[0] == 1 && in.size() > 3) {
    out[0] = in;
    return in.size() <= SHRUB_RECORD_MAX;
  }
  if (in[0] != 2 || in.size() < 5) {
    return false;
  }
  size_t at = 5;
  for (int left = in[4]; left > 0; left--) {
    if (at >= in.size()) {
      return false;
    }
    int k = in[at++];
    size_t size = 0;
    bool more = true;
    for (int s = 0; more && s < 21; s += 7) {
      if (at >= in.size()) {
        return false;
      }
      more = in[at] & 0x80;
      size |= (size_t)(in[at++] & 0x7F) << s;
    }
    if (more || k >= SHRUB_SEQS || !size || size > in.size() - at || size + 3 > SHRUB_RECORD_MAX || !out[k].empty()) {
      return false;
    }
    out[k] = {1, in[1], in[2]};
    out[k].insert(out[k].end(), in.begin() + at, in.begin() + at + size);
    at += size;
  }
  return at == in.size();
}

std::vector<uint8_t> shrubfmt::joinSeqs(const std::vector<uint8_t> seqs[SHRUB_SEQS]) {
  std::vector<uint8_t> out;
  for (int k = 0; k < SHRUB_SEQS; k++) {
    const std::vector<uint8_t>& s = seqs[k];
    if (s.size() <= 3) {
      continue;
    }
    if (out.empty()) {
      out = {2, s[1], s[2], 0, 0};
    }
    out[4]++;
    out.push_back((uint8_t)k);
    size_t n = s.size() - 3;
    for (; n > 0x7F; n >>= 7) {
      out.push_back((uint8_t)(n | 0x80));
    }
    out.push_back((uint8_t)n);
    out.insert(out.end(), s.begin() + 3, s.end());
  }
  return out;
}

bool shrubfmt::bankGood(const std::vector<uint8_t>& image) {
  if (image.size() < SHRUB_BANK_DATA || image.size() > SHRUB_BANK_MAX || memcmp(image.data(), "SHWT", 4)) {
    return false;
  }
  uint32_t n = le32(&image[16]);
  return n == image.size() - SHRUB_BANK_DATA && sloopfmt::crc32(image.data() + SHRUB_BANK_DATA, n) == le32(&image[20]);
}

std::string shrubfmt::fileName(const std::string& preset) {
  std::string s;
  for (char c : preset) {
    s += strchr("\\/:*?\"<>|.", c) || (unsigned char)c < 0x20 || (unsigned char)c > 0x7E ? '_' : c;
  }
  while (!s.empty() && s.back() == ' ') {
    s.pop_back();
  }
  s.erase(0, s.find_first_not_of(' ') == std::string::npos ? 0 : s.find_first_not_of(' '));
  return s.empty() ? "preset" : s;
}

bool shrubfmt::older(const std::string& a, const std::string& b) {
  const char *p = a.c_str(), *q = b.c_str();
  while (*p || *q) {
    char* e;
    long x = strtol(p, &e, 10);
    p = *e ? e + 1 : e;
    long y = strtol(q, &e, 10);
    q = *e ? e + 1 : e;
    if (x != y) {
      return x < y;
    }
  }
  return false;
}
