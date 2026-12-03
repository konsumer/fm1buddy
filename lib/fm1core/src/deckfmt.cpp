#ifndef __clang__
#pragma GCC optimize("O3")  // (millions of samples a track)
#endif
#include "deckfmt.h"

#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <vector>

static const int16_t STEP[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
    107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963,
    1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484,
    7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
static const int8_t MOVE[8] = {-1, -1, -1, -1, 2, 4, 6, 8};

struct Ima {
  int pred = 0, idx = 0;
};

static inline void take(Ima& a, int n) {
  int s = STEP[a.idx], d = s >> 3;
  if (n & 4) {
    d += s;
  }
  if (n & 2) {
    d += s >> 1;
  }
  if (n & 1) {
    d += s >> 2;
  }
  a.pred = std::min(32767, std::max(-32768, a.pred + (n & 8 ? -d : d)));
  a.idx = std::min(88, std::max(0, a.idx + MOVE[n & 7]));
}

static inline int encode(Ima& a, int s) {
  int d = s - a.pred, n = 0, step = STEP[a.idx];
  if (d < 0) {
    n = 8;
    d = -d;
  }
  if (d >= step) {
    n |= 4;
    d -= step;
  }
  if (d >= step >> 1) {
    n |= 2;
    d -= step >> 1;
  }
  if (d >= step >> 2) {
    n |= 1;
  }
  take(a, n);
  return n;
}

static uint32_t u32(const uint8_t* p) {
  return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put32(uint8_t* p, uint32_t v) {
  for (int i = 0; i < 4; i++) {
    p[i] = v >> (8 * i);
  }
}

struct Wav {
  uint32_t data, frames, rate;
  int channels, bytes;
};

static bool wavHead(int fd, Wav& w, std::string& why) {
  uint8_t b[40];
  off_t size = lseek(fd, 0, SEEK_END), at = 12;
  bool fmt = false;
  lseek(fd, 0, SEEK_SET);
  if (read(fd, b, 12) != 12 || memcmp(b, "RIFF", 4) || memcmp(b + 8, "WAVE", 4)) {
    why = "not a .wav";
    return false;
  }
  for (; at + 8 <= size;) {
    lseek(fd, at, SEEK_SET);
    if (read(fd, b, 8) != 8) {
      break;
    }
    uint32_t n = u32(b + 4);
    if (!memcmp(b, "fmt ", 4) && n >= 16) {
      uint32_t k = std::min<uint32_t>(n, 40);
      if (read(fd, b, k) != (int)k) {
        break;
      }
      int tag = b[0] | b[1] << 8, bits = b[14] | b[15] << 8;
      if (tag == 0xFFFE && k >= 26) {
        tag = b[24] | b[25] << 8;
      }
      w.channels = b[2] | b[3] << 8;
      w.rate = u32(b + 4);
      w.bytes = bits / 8;
      if (tag != 1 || bits % 8 || w.bytes < 1 || w.bytes > 4 || w.channels < 1 || w.channels > 2 || w.rate < 4000 ||
          w.rate > 192000) {
        why = "PCM only (8, 16, 24 or 32 bit, 1 or 2 channels)";
        return false;
      }
      fmt = true;
    } else if (!memcmp(b, "data", 4)) {
      w.data = (uint32_t)at + 8;
      n = (uint32_t)std::min<off_t>(n, size - at - 8);  // (some say more than there is)
      if (!fmt) {
        break;
      }
      w.frames = n / (w.channels * w.bytes);
      if (!w.frames) {
        why = "it's empty";
        return false;
      }
      return true;
    }
    at += 8 + (off_t)n + (n & 1);
  }
  why = "no sound in it";
  return false;
}

bool deckfmt::convert(const std::string& wav, const std::string& out, std::string& why, bool (*more)(uint32_t, uint32_t)) {
  why.clear();
  int fd = open(wav.c_str(), O_RDONLY);
  if (fd < 0) {
    why = "can't open it";
    return false;
  }
  Wav w;
  if (!wavHead(fd, w, why)) {
    close(fd);
    return false;
  }
  uint64_t frames64 = (uint64_t)w.frames * DECK_RATE / w.rate;
  std::string tmp = out + ".tmp";  // (a name of its own until it's whole)
  int to = frames64 && frames64 < 100000000 ? open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0666) : -1;
  if (to < 0) {
    why = frames64 ? "can't write to the SD card" : "it's too short";
    close(fd);
    return false;
  }
  uint32_t frames = (uint32_t)frames64, blocks = (frames + DECK_FRAMES - 1) / DECK_FRAMES, total = 0;
  std::vector<uint8_t> in(4096), part(8), w8(4096);  // (4 KB: internal RAM, straight to and from the SD card)
  uint32_t have = 0, at = 0, read_ = 0, held = 0, size = w.channels * w.bytes;
  bool ok = true, stopped = false;
  // the next of the .wav's frames: s[0], s[1]. After its end, silence
  auto frame = [&](int* s) {
    uint8_t f[8] = {0};
    for (uint32_t k = 0; k < size; k++) {
      if (at == have) {
        at = 0;
        int n = read_ < w.frames * size ? read(fd, in.data(), std::min<uint32_t>(in.size() - (w.data + read_) % in.size(), w.frames * size - read_)) : 0;
        if (n <= 0) {
          ok = ok && read_ >= w.frames * size;
          have = 0;
          s[0] = s[1] = 0;
          return;
        }
        have = n;
        read_ += n;
      }
      f[k] = in[at++];
    }
    for (int c = 0; c < w.channels; c++) {
      const uint8_t* p = f + c * w.bytes;
      s[c] = w.bytes == 1 ? (p[0] - 128) * 256 : (int16_t)(p[w.bytes - 2] | p[w.bytes - 1] << 8);
    }
    if (w.channels == 1) {
      s[1] = s[0];
    }
  };
  auto put = [&](const uint8_t* p, uint32_t n) {
    for (uint32_t k = 0; k < n; k++) {
      w8[held++] = p[k];
      if (held == w8.size()) {
        ok = ok && write(to, w8.data(), held) == (int)held;
        held = 0;
      }
    }
  };
  lseek(fd, w.data, SEEK_SET);
  uint8_t h[DECK_BLOCK] = {'2', 'T', 'R', 'N', 1};
  put32(h + 8, frames);
  put32(h + 12, blocks);
  struct stat st;
  put32(h + 16, fstat(fd, &st) ? 0 : (uint32_t)st.st_size);
  put(h, sizeof h);
  int a[2], b[2];
  frame(a);
  frame(b);
  Ima ima[2];
  // the step through the .wav for each of ours, Q32, so it stays in place over a long track
  uint64_t step = ((uint64_t)w.rate << 32) / DECK_RATE, pos = 0;
  for (uint32_t k = 0; ok && k < blocks; k++) {
    uint8_t o[DECK_BLOCK];
    for (int c = 0; c < 2; c++) {
      o[c * 4] = ima[c].pred;
      o[c * 4 + 1] = ima[c].pred >> 8;
      o[c * 4 + 2] = ima[c].idx;
      o[c * 4 + 3] = 0;
    }
    for (int i = 0; i < DECK_FRAMES; i++) {
      int q = (int)(pos >> 17), l, r;  // Q15 of what's between a and b
      l = a[0] + ((b[0] - a[0]) * (int64_t)q >> 15);
      r = a[1] + ((b[1] - a[1]) * (int64_t)q >> 15);
      o[8 + i] = total < frames ? encode(ima[0], l) | encode(ima[1], r) << 4 : 0;
      total++;
      for (pos += step; pos >> 32; pos -= 1ull << 32) {
        a[0] = b[0], a[1] = b[1];
        frame(b);
      }
    }
    put(o, sizeof o);
    if (!(k & 63) && more && !more(k, blocks)) {
      stopped = true;
      break;
    }
  }
  if (ok && !stopped && held) {
    ok = write(to, w8.data(), held) == (int)held;
  }
  close(fd);
  ok = !close(to) && ok;
  if (ok && !stopped) {
    remove(out.c_str());
    ok = !rename(tmp.c_str(), out.c_str());
  }
  if (!ok || stopped) {
    remove(tmp.c_str());
    if (!stopped) {
      why = "the SD card: can't read or write";
    }
    return false;
  }
  return true;
}

bool deckfmt::head(const std::string& path, Head& h) {
  uint8_t b[20];
  struct stat st;
  int fd = open(path.c_str(), O_RDONLY);
  if (fd < 0) {
    return false;
  }
  bool ok = read(fd, b, sizeof b) == (int)sizeof b && !memcmp(b, "2TRN", 4) && u32(b + 4) == 1 && !fstat(fd, &st);
  close(fd);
  if (ok) {
    h = {u32(b + 8), u32(b + 12), u32(b + 16)};
    ok = h.frames && h.blocks == (h.frames + DECK_FRAMES - 1) / DECK_FRAMES &&
         (uint64_t)st.st_size == DECK_BLOCK + (uint64_t)h.blocks * DECK_BLOCK;
  }
  return ok;
}

void deckfmt::decode(const uint8_t* p, int16_t* pcm) {
  Ima a[2];
  for (int c = 0; c < 2; c++) {
    a[c].pred = (int16_t)(p[c * 4] | p[c * 4 + 1] << 8);
    a[c].idx = std::min<int>(p[c * 4 + 2], 88);
  }
  for (int i = 0; i < DECK_FRAMES; i++) {
    take(a[0], p[8 + i] & 15);
    take(a[1], p[8 + i] >> 4);
    pcm[i * 2] = a[0].pred;
    pcm[i * 2 + 1] = a[1].pred;
  }
}
