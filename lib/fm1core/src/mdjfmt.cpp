// (millions of samples a track: the board's build is for size otherwise)
#pragma GCC optimize("O3")
#include "mdjfmt.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <algorithm>

#include "memory.h"

using namespace mdjfmt;

static uint32_t le(const uint8_t* p, int n) {
  uint32_t v = 0;
  for (int i = 0; i < n; i++) {
    v |= (uint32_t)p[i] << (8 * i);
  }
  return v;
}

// ------------------------------------------------------------------------------------------- .wav ---
// "INFO", then its own chunks: IART the artist, INAM the title
static void readInfo(FILE* f, uint32_t len, Wav& out) {
  if (len < 4 || len > 65536) {
    return;
  }
  std::vector<uint8_t> b(len);
  if (fread(b.data(), 1, len, f) != len || memcmp(b.data(), "INFO", 4)) {
    return;
  }
  for (uint32_t i = 4; i + 8 <= len;) {
    uint32_t n = le(&b[i + 4], 4);
    if (n > len - i - 8) {
      return;
    }
    std::string s((const char*)&b[i + 8], strnlen((const char*)&b[i + 8], n));
    if (!memcmp(&b[i], "IART", 4)) {
      out.artist = s;
    } else if (!memcmp(&b[i], "INAM", 4)) {
      out.title = s;
    }
    i += 8 + n + (n & 1);
  }
}

bool mdjfmt::openWav(FILE* f, Wav& out, std::string& why) {
  out = {};
  uint8_t h[40];
  fseek(f, 0, SEEK_END);
  long size = ftell(f);
  fseek(f, 0, SEEK_SET);
  if (size < 44 || fread(h, 1, 12, f) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) {
    why = "not a .wav";
    return false;
  }
  bool fmt = false;
  uint32_t dataLen = 0;
  for (int64_t at = 12; at + 8 <= size;) {
    if (fseek(f, (long)at, SEEK_SET) || fread(h, 1, 8, f) != 8) {
      break;
    }
    uint32_t len = le(h + 4, 4);
    if (!memcmp(h, "fmt ", 4) && !fmt && len >= 16) {
      uint32_t n = len < 40 ? len : 40;
      if (fread(h, 1, n, f) != n) {
        break;
      }
      uint32_t tag = le(h, 2);
      if (tag == 0xFFFE && n >= 26) {
        tag = le(h + 24, 2);
      }
      out.channels = le(h + 2, 2);
      out.rate = le(h + 4, 4);
      out.bits = le(h + 14, 2);
      if (tag != 1 || !out.channels || out.channels > 8 || out.rate < 8000 || out.rate > 192000 ||
          (out.bits != 8 && out.bits != 16 && out.bits != 24 && out.bits != 32)) {
        why = tag == 1 ? "a .wav it can't read" : "not a PCM .wav";
        return false;
      }
      fmt = true;
    } else if (!memcmp(h, "data", 4) && !out.data) {
      out.data = (long)at + 8;
      dataLen = (uint32_t)std::min<int64_t>(len, size - out.data);
    } else if (!memcmp(h, "LIST", 4)) {
      readInfo(f, len, out);
    }
    at += 8 + (int64_t)len + (len & 1);
  }
  if (!fmt || !out.data) {
    why = "a .wav with no sound";
    return false;
  }
  out.frames = dataLen / (out.channels * out.bits / 8);
  if (!out.frames) {
    why = "a .wav with no sound";
    return false;
  }
  return true;
}

uint32_t mdjfmt::zoomCols(const Wav& w) {
  return (uint32_t)std::max<uint64_t>(1, ((uint64_t)w.frames * MDJ_CPS + w.rate - 1) / w.rate);
}

// ----------------------------------------------------------------------------------- the waveforms ---
#define LOW_HZ 220.0f
#define MID_HZ 2500.0f

static float onePole(float hz, float rate) {
  return 1.0f - expf(-2.0f * (float)M_PI * hz / rate);
}

// the loudest of each of n columns, 3 bands (column = frame * n / frames, without dividing at each frame)
struct Cols {
  std::vector<float> v;
  uint32_t n, frames, col = 0;
  uint64_t next;
  Cols(uint32_t n, uint32_t frames) : v(n * 3), n(n), frames(frames) { next = end(); }
  uint64_t end() const { return ((uint64_t)(col + 1) * frames + n - 1) / n; }
  void add(uint32_t f, float lo, float mid, float hi) {
    while (f >= next && col + 1 < n) {
      col++;
      next = end();
    }
    float* p = &v[col * 3];
    p[0] = lo > p[0] ? lo : p[0];
    p[1] = mid > p[1] ? mid : p[1];
    p[2] = hi > p[2] ? hi : p[2];
  }
  void write(std::vector<uint8_t>& out) const {
    float mx[3] = {};
    for (size_t i = 0; i < v.size(); i++) {
      mx[i % 3] = std::max(mx[i % 3], v[i]);
    }
    for (size_t i = 0; i < v.size(); i++) {
      float m = mx[i % 3] > 0 ? mx[i % 3] : 1;
      out.push_back((uint8_t)std::min(255.0f, floorf(v[i] * 255.0f / m + 0.5f)));
    }
  }
};

// ---------------------------------------------------------------------------------------- the beat ---
#define SMOOTH 1.8  // how much earlier smoothing makes an onset
#define ENV_HZ 200  // how often the loudness is looked at, for the beat

// how much of env goes at this tempo, over all of it: a Fourier sum at the beat and at 2 and 4 times it (they tell
// close tempos apart better)
static double pull(const std::vector<float>& env, double bpm) {
  double sum = 0;
  for (int h = 1; h <= 4; h *= 2) {
    // (in floats, turned along a step at a time, put right every 256: a sine each step would take minutes on the S3)
    double w = 2 * M_PI * bpm / 60 * h / ENV_HZ;
    float cs = (float)cos(w), sn = (float)sin(w);
    double re = 0, im = 0;
    for (size_t i = 0; i < env.size(); i += 256) {
      float c = (float)cos(w * i), s = (float)sin(w * i), a = 0, b = 0;
      size_t to = std::min(env.size(), i + 256);
      for (size_t k = i; k < to; k++) {
        a += env[k] * c;
        b += env[k] * s;
        float t = c * cs - s * sn;
        s = c * sn + s * cs;
        c = t;
      }
      re += a, im += b;
    }
    sum += sqrt(re * re + im * im) / sqrt((double)h);
  }
  return sum;
}

// more: called now and then, false to stop
template <typename F>
static void findBeat(std::vector<float>& env, double& bpm, double& first, F more) {
  bpm = first = 0;
  size_t n = env.size();
  if (n < ENV_HZ * 8) {
    return;  // (too short to say)
  }
  // only what rises, against what's around it (half a second)
  // (each with what follows it, 20 ms: a low note's own swings aren't onsets)
  for (size_t i = 0; i + 4 < n; i++) {
    env[i] = (env[i] + env[i + 1] + env[i + 2] + env[i + 3]) * 0.25f;
  }
  std::vector<float> on(n);
  float avg = 0, total = 0;
  n -= 4;
  for (size_t i = 1; i < n; i++) {
    float d = env[i] > env[i - 1] ? env[i] - env[i - 1] : 0;
    avg += (d - avg) * (2.0f / ENV_HZ);
    on[i] = d > avg ? d - avg : 0;
    total += on[i];
  }
  if (total <= 0) {
    return;
  }
  // roughly: how alike it is to itself a beat later (and 2, 4 of them), tempos near 125 first (70 to 180)
  int maxLag = ENV_HZ * 60 / 70 * 4 + 4;
  std::vector<float> ac(maxLag + 1);
  // (at half the rate: it's only roughly. The lags between are what's next to them)
  std::vector<float> half(n / 2);
  for (size_t i = 0; i < half.size(); i++) {
    half[i] = on[2 * i] + on[2 * i + 1];
  }
  for (int lag = 1; lag * 2 <= maxLag && (size_t)lag < half.size(); lag++) {
    float s = 0;
    const float *a = half.data() + lag, *b = half.data();
    for (size_t i = half.size() - lag; i; i--) {
      s += *a++ * *b++;
    }
    ac[lag * 2] = s / (half.size() - lag);
    if (!more()) {
      return;
    }
  }
  for (int lag = 3; lag < maxLag; lag += 2) {
    ac[lag] = (ac[lag - 1] + ac[lag + 1]) / 2;
  }
  float flat = 0;  // (what any lag has)
  for (int lag = ENV_HZ / 4; lag <= maxLag; lag++) {
    flat += ac[lag] / (maxLag - ENV_HZ / 4 + 1);
  }
  for (float& a : ac) {
    a = a > flat ? a - flat : 0;
  }
  auto at = [&](double lag) {
    int k = (int)lag;
    float f = (float)(lag - k);
    if (k + 1 > maxLag) {
      return 0.0f;
    }
    float a = ac[k] * (1 - f) + ac[k + 1] * f;  // (an onset a bin early or late still counts)
    return std::max(a, std::max(k ? ac[k - 1] : 0, ac[k + 1]) * 0.8f);
  };
  double best = 0, rough = 0;
  for (double b = 70; b <= 180; b += 0.25) {
    double lag = ENV_HZ * 60 / b;
    double o = log2(b / 125);
    double s = (at(lag) + 0.7 * at(lag * 2) + 0.5 * at(lag * 4)) * exp(-0.5 * o * o / (0.6 * 0.6));
    if (s > best) {
      best = s, rough = b;
    }
  }
  if (best <= 0) {
    return;
  }
  // closely: over all of the track, in finer and finer steps
  double at0 = rough, span = 2.0, step = 0.1;
  for (int pass = 0; pass < 3; pass++) {
    double bestHere = -1, where = at0;
    for (double b = at0 - span; b <= at0 + span + 1e-9; b += step) {
      double s = pull(on, b);
      if (!more()) {
        return;
      }
      if (s > bestHere) {
        bestHere = s, where = b;
      }
    }
    at0 = where;
    span = step, step /= 10;
    best = bestHere;
  }
  bpm = at0;
  // most tracks are made at a whole (or half) BPM: that one, if it fits as well
  for (double whole : {round(bpm), round(bpm * 2) / 2}) {
    if (fabs(whole - bpm) < 0.06 && pull(on, whole) > best * 0.97) {
      bpm = whole;
      break;
    }
  }
  // where the beats are: the offset that has the most on them (a beat's own sound more than what's between)
  double period = 60 / bpm * ENV_HZ, bestOff = 0, bestSum = -1;
  for (double off = 0; off < period; off += 0.25) {
    double s = 0;
    for (double t = off; t + 2 < n; t += period) {
      size_t k = (size_t)t;
      float f = (float)(t - k);
      s += on[k] * (1 - f) + on[k + 1] * f + (k ? on[k - 1] * 0.5f : 0) + on[k + 2] * 0.25f;
    }
    if (s > bestSum) {
      bestSum = s, bestOff = off;
    }
  }
  first = fmod(bestOff + SMOOTH, period) / ENV_HZ;
}

// ----------------------------------------------------------------------------------------- the key ---
#define FFT_N 4096

static void fft(std::vector<float>& re, std::vector<float>& im) {
  int n = (int)re.size();
  for (int i = 1, j = 0; i < n; i++) {
    int bit = n >> 1;
    for (; j & bit; bit >>= 1) {
      j ^= bit;
    }
    j ^= bit;
    if (i < j) {
      std::swap(re[i], re[j]);
      std::swap(im[i], im[j]);
    }
  }
  for (int len = 2; len <= n; len <<= 1) {
    float a = -2 * (float)M_PI / len, wr = cosf(a), wi = sinf(a);
    for (int i = 0; i < n; i += len) {
      float c = 1, s = 0;
      for (int k = 0; k < len / 2; k++) {
        int p = i + k, q = p + len / 2;
        float xr = re[q] * c - im[q] * s, xi = re[q] * s + im[q] * c;
        re[q] = re[p] - xr, im[q] = im[p] - xi;
        re[p] += xr, im[p] += xi;
        float t = c * wr - s * wi;
        s = c * wi + s * wr;
        c = t;
      }
    }
  }
}

// how much of each of the 12 notes there is, from the sound at about 5.5 kHz
struct Chroma {
  std::vector<float> in, re, im;
  size_t fill = 0;
  float rate, sum[12] = {};
  explicit Chroma(float rate) : in(FFT_N), rate(rate) {}
  void add(float x) {
    in[fill++] = x;
    if (fill < FFT_N) {
      return;
    }
    fill = 0;
    re = in;
    im.assign(FFT_N, 0);
    for (int i = 0; i < FFT_N; i++) {
      re[i] *= 0.5f - 0.5f * cosf(2 * (float)M_PI * i / FFT_N);
    }
    fft(re, im);
    float here[12] = {}, total = 0;
    for (int k = 1; k < FFT_N / 2 - 1; k++) {
      float hz = k * rate / FFT_N;
      if (hz < 65 || hz > 1400) {
        continue;
      }
      auto mag = [&](int i) { return re[i] * re[i] + im[i] * im[i]; };
      float m = mag(k);
      if (m < mag(k - 1) || m < mag(k + 1)) {
        continue;  // (the peaks only)
      }
      float note = 69 + 12 * log2f(hz / 440);
      int near = (int)lroundf(note);
      m = sqrtf(m) * (1 - fabsf(note - near));
      here[near % 12] += m;
      total += m;
    }
    if (total > 1e-3f) {
      for (int i = 0; i < 12; i++) {
        sum[i] += here[i] / total;
      }
    }
  }
  std::string key() const {
    // Krumhansl and Kessler's: how much each note belongs in a major and a minor key
    static const float MAJ[12] = {6.35f, 2.23f, 3.48f, 2.33f, 4.38f, 4.09f, 2.52f, 5.19f, 2.39f, 3.66f, 2.29f, 2.88f};
    static const float MIN[12] = {6.33f, 2.68f, 3.52f, 5.38f, 2.60f, 3.53f, 2.54f, 4.75f, 3.98f, 2.69f, 3.34f, 3.17f};
    float all = 0, best = -2;
    for (float s : sum) {
      all += s;
    }
    if (all <= 0) {
      return "";
    }
    int root = 0;
    bool minor = false;
    for (int m = 0; m < 2; m++) {
      const float* p = m ? MIN : MAJ;
      float pm = 0;
      for (int i = 0; i < 12; i++) {
        pm += p[i] / 12;
      }
      for (int r = 0; r < 12; r++) {
        float xy = 0, xx = 0, yy = 0;
        for (int i = 0; i < 12; i++) {
          float x = sum[(i + r) % 12] - all / 12, y = p[i] - pm;
          xy += x * y, xx += x * x, yy += y * y;
        }
        float c = xx > 0 ? xy / sqrtf(xx * yy) : -1;
        if (c > best) {
          best = c, root = r, minor = m;
        }
      }
    }
    return best > 0.3f ? camelot(root, minor) : "";
  }
};

// ------------------------------------------------------------------------------------- all of it ---
#define CHUNK 4096  // (small enough that it's in the internal RAM: the SD card reads straight into it)

bool mdjfmt::analyse(FILE* f, const Wav& w, bool tempo, Analysis& out, bool (*progress)(uint32_t, uint32_t), std::string& why) {
  uint32_t ncols = zoomCols(w), frame = w.channels * w.bits / 8;
  uint32_t hop = std::max<uint32_t>(1, w.rate / ENV_HZ);
  // (the columns as floats, the beat's loudness and its work, and the .wvz)
  if (!roomFor((size_t)ncols * 15 + (tempo ? (size_t)(w.frames / hop) * 8 + FFT_N * 12 : 0) + CHUNK + 4096)) {
    why = "too long for the memory";
    return false;
  }
  int fd = fileno(f);
  fseek(f, 0, SEEK_SET);
  if (lseek(fd, w.data, SEEK_SET) < 0) {
    why = "can't read it";
    return false;
  }
  Cols over(MDJ_COLS, w.frames), zoom(ncols, w.frames);
  float aLow = onePole(LOW_HZ, (float)w.rate), aMid = onePole(MID_HZ, (float)w.rate);
  float lp1 = 0, lp2 = 0;
  std::vector<float> env;
  float eLow = 0, eAll = 0;
  uint32_t inHop = 0;
  if (tempo) {
    env.reserve(w.frames / hop + 1);
  }
  // the key's: down to about 5.5 kHz, what's above it taken off first
  uint32_t dec = std::max<uint32_t>(1, w.rate / 5512), inDec = 0;
  Chroma chroma((float)w.rate / dec);
  float aKey = onePole(1500, (float)w.rate), k1 = 0, k2 = 0, k3 = 0;

  std::vector<uint8_t> buf(CHUNK), part(frame);  // part: a frame across two reads
  uint32_t inPart = 0;
  long at = w.data;
  float scale = 1.0f / (float)(1ull << (w.bits - 1)) / w.channels;
  uint32_t n = 0;
  while (n < w.frames) {
    // up to a whole CHUNK of the file, so every read but the first is whole sectors
    int got = (int)read(fd, buf.data(), CHUNK - at % CHUNK);
    if (got <= 0) {
      why = "can't read it all";
      return false;
    }
    at += got;
    const uint8_t *from = buf.data(), *stop = from + got;
    while (n < w.frames && from < stop) {
      const uint8_t* p = from;
      if (inPart || (uint32_t)(stop - from) < frame) {
        uint32_t k = std::min<uint32_t>(frame - inPart, (uint32_t)(stop - from));
        memcpy(&part[inPart], from, k);
        from += k;
        inPart += k;
        if (inPart < frame) {
          break;
        }
        inPart = 0;
        p = part.data();
      } else {
        from += frame;
      }
      n++;
      float x = 0;
      for (uint32_t c = 0; c < w.channels; c++, p += w.bits / 8) {
        switch (w.bits) {
          case 8:
            x += (float)p[0] - 128;
            break;
          case 16:
            x += (int16_t)(p[0] | p[1] << 8);
            break;
          case 24:
            x += (float)((int32_t)((uint32_t)p[0] << 8 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 24) >> 8);
            break;
          default:
            x += (float)(int32_t)le(p, 4);
        }
      }
      x *= scale;
      lp1 += aLow * (x - lp1);
      lp2 += aMid * (x - lp2);
      float lo = fabsf(lp1), mid = fabsf(lp2 - lp1), hi = fabsf(x - lp2);
      over.add(n - 1, lo, mid, hi);
      zoom.add(n - 1, lo, mid, hi);
      if (!tempo) {
        continue;
      }
      eLow += lp1 * lp1;
      eAll += x * x;
      if (++inHop == hop) {
        env.push_back(log1pf(100 * sqrtf(eLow / hop)) * 2 + log1pf(100 * sqrtf(eAll / hop)));  // the kick most
        eLow = eAll = 0;
        inHop = 0;
      }
      k1 += aKey * (x - k1);
      k2 += aKey * (k1 - k2);
      k3 += aKey * (k2 - k3);
      if (++inDec == dec) {
        inDec = 0;
        chroma.add(k3);
      }
    }
    if (progress && !progress(n, w.frames)) {
      why.clear();
      return false;
    }
  }
  out = {};
  over.write(out.wave);
  static const uint8_t MAGIC[6] = {'F', 'W', 'Z', '1', MDJ_CPS, 0};
  out.wvz.reserve(16 + ncols * 3);
  out.wvz.assign(16, 0);
  memcpy(out.wvz.data(), MAGIC, sizeof MAGIC);
  for (int i = 0; i < 4; i++) {
    out.wvz[8 + i] = (uint8_t)(ncols >> (8 * i));
  }
  zoom.write(out.wvz);
  out.seconds = w.frames / w.rate;
  if (tempo) {
    bool stopped = false;
    findBeat(env, out.bpm, out.first, [&]() {
      stopped = stopped || (progress && !progress(w.frames, w.frames));
      return !stopped;
    });
    if (stopped) {
      why.clear();
      return false;
    }
    // (a hop is a whole number of frames, so env goes at w.rate / hop, not quite ENV_HZ)
    double real = (double)w.rate / hop / ENV_HZ;
    out.bpm *= real;
    out.first /= real;
    double whole = round(out.bpm * 2) / 2;
    if (fabs(whole - out.bpm) < 0.02) {
      out.bpm = whole;
    }
    out.key = chroma.key();
  }
  return true;
}

// --------------------------------------------------------------------------------------- the texts ---
std::string mdjfmt::fold(const std::string& s, size_t max) {
  std::string o;
  for (size_t i = 0; i < s.size() && o.size() < max; i++) {
    uint8_t c = (uint8_t)s[i];
    if ((c & 0xC0) == 0x80) {
      continue;  // (the rest of a UTF-8 character: one "?" for all of it)
    }
    o += c == '\t' || c == '\r' || c == '\n' ? ' ' : c < 128 ? (char)c
                                                             : '?';
  }
  return o;
}

std::string mdjfmt::clean(const std::string& s, size_t max) {
  std::string o;
  for (char c : s) {
    bool gap = c == '\r' || c == '\n' || c == '\t';
    if (gap && !o.empty() && o.back() == '\1') {
      continue;
    }
    o += gap ? '\1' : c == '=' ? '-'
                               : c;
  }
  std::replace(o.begin(), o.end(), '\1', ' ');
  size_t a = o.find_first_not_of(' '), b = o.find_last_not_of(' ');
  return a == std::string::npos ? "" : fold(o.substr(a, b - a + 1), max);
}

static std::string num(double v) {
  char s[24];
  snprintf(s, sizeof s, "%.3f", v);
  return s;
}

std::string mdjfmt::meta(const Track& t) {
  std::string o, a = clean(t.artist, MDJ_FIELD), b = clean(t.title, MDJ_FIELD);
  o += a.empty() ? "" : "artist=" + a + "\n";
  o += b.empty() ? "" : "title=" + b + "\n";
  o += t.bpm > 0 ? "bpm=" + num(t.bpm) + "\n" : "";
  o += t.key.empty() ? "" : "key=" + t.key + "\n";
  return o;
}

std::string mdjfmt::txt(const Track& t) {
  return t.bpm > 0 ? "bpm = " + num(t.bpm) + "\nfirst_beat = " + num(t.first) + "\n" : "";
}

// each "name = value" line
template <typename F>
static void lines(const std::string& text, F fn) {
  auto trim = [](std::string s) {
    size_t a = s.find_first_not_of(" \r\t"), b = s.find_last_not_of(" \r\t");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
  };
  for (size_t i = 0; i < text.size();) {
    size_t e = text.find('\n', i);
    e = e == std::string::npos ? text.size() : e;
    std::string l = text.substr(i, e - i);
    size_t q = l.find('=');
    if (q != std::string::npos) {
      fn(trim(l.substr(0, q)), trim(l.substr(q + 1)));
    }
    i = e + 1;
  }
}

void mdjfmt::readMeta(const std::string& text, Track& t) {
  lines(text, [&](const std::string& k, const std::string& v) {
    if (k == "artist") {
      t.artist = v;
    } else if (k == "title") {
      t.title = v;
    } else if (k == "key") {
      t.key = v;
    } else if (k == "bpm" && atof(v.c_str()) > 0) {
      t.bpm = atof(v.c_str());
    }
  });
}

void mdjfmt::readTxt(const std::string& text, Track& t) {
  lines(text, [&](const std::string& k, const std::string& v) {
    if (k == "bpm" && atof(v.c_str()) > 0) {
      t.bpm = atof(v.c_str());
    } else if (k == "first_beat") {
      t.first = atof(v.c_str());
    }
  });
}

std::string mdjfmt::idxLine(const std::string& file, const Track& t, uint32_t seconds) {
  return fold(file, MDJ_NAME) + "\t" + clean(t.artist, MDJ_FIELD) + "\t" + clean(t.title, MDJ_FIELD) + "\t" +
         (t.bpm > 0 ? num(t.bpm) : "0") + "\t" + t.key + "\t" + std::to_string(seconds) + "\t" + num(t.first);
}

static std::string lower(std::string s) {
  for (char& c : s) {
    c = c >= 'A' && c <= 'Z' ? (char)(c + 32) : c;
  }
  return s;
}

std::string mdjfmt::index(std::vector<std::string> ls) {
  std::stable_sort(ls.begin(), ls.end(), [](const std::string& a, const std::string& b) {
    return lower(a.substr(0, a.find('\t'))) < lower(b.substr(0, b.find('\t')));
  });
  if (ls.size() > MDJ_TRACKS) {
    ls.resize(MDJ_TRACKS);
  }
  std::string o = "MDJ-IDX 1\n";
  for (auto& l : ls) {
    o += l + "\n";
  }
  return o;
}

std::vector<Entry> mdjfmt::readIndex(const std::string& text) {
  std::vector<Entry> out;
  if (text.compare(0, 9, "MDJ-IDX 1")) {
    return out;
  }
  size_t i = text.find('\n');
  while (i != std::string::npos && i + 1 < text.size()) {
    size_t e = text.find('\n', i + 1);
    std::string l = text.substr(i + 1, e == std::string::npos ? e : e - i - 1);
    std::string f[7];
    size_t at = 0;
    for (int k = 0; k < 7 && at != std::string::npos; k++) {
      size_t t = l.find('\t', at);
      f[k] = l.substr(at, t == std::string::npos ? t : t - at);
      at = t == std::string::npos ? t : t + 1;
    }
    if (!f[0].empty()) {
      Entry n;
      n.file = f[0];
      n.track.artist = f[1], n.track.title = f[2], n.track.key = f[4];
      n.track.bpm = atof(f[3].c_str()), n.track.first = atof(f[6].c_str());
      n.seconds = (uint32_t)atoi(f[5].c_str());
      out.push_back(n);
    }
    i = e;
  }
  return out;
}

void mdjfmt::fromName(const std::string& file, Track& t) {
  std::string s = file.substr(0, file.rfind('.'));
  size_t d = s.find(" - ");
  if (d == std::string::npos) {
    t.title = t.title.empty() ? s : t.title;
    return;
  }
  t.artist = t.artist.empty() ? s.substr(0, d) : t.artist;
  t.title = t.title.empty() ? s.substr(d + 3) : t.title;
}

std::string mdjfmt::camelot(int semitone, bool minor) {
  int n = (8 + 7 * (semitone - (minor ? 9 : 0)) + 120) % 12;
  return std::to_string(n ? n : 12) + (minor ? "A" : "B");
}
