#include "deckfmt.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <vector>

static bool bad;
#define CHECK(x)                                  \
  if (!(x)) {                                     \
    printf("FAILED line %d: %s\n", __LINE__, #x); \
    bad = true;                                   \
  }

static double wave(double t, int c) {
  return 0.4 * sin(2 * M_PI * (c ? 330 : 220) * t) + 0.2 * sin(2 * M_PI * 1500 * t);
}

static void make(const char* path, int rate, int ch, int bits, double secs) {
  uint32_t n = rate * secs, size = n * ch * bits / 8, v;
  FILE* f = fopen(path, "wb");
  uint8_t h[44] = {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ', 16, 0, 0, 0, 1, 0, (uint8_t)ch, 0};
  memcpy(h + 24, &rate, 4);
  v = rate * ch * bits / 8, memcpy(h + 28, &v, 4);
  h[32] = ch * bits / 8, h[34] = bits;
  memcpy(h + 36, "data", 4), memcpy(h + 40, &size, 4);
  fwrite(h, 1, 44, f);
  for (uint32_t i = 0; i < n; i++) {
    for (int c = 0; c < ch; c++) {
      double s = wave((double)i / rate, c);
      int32_t x = bits == 8 ? (int32_t)lround(s * 127) + 128 : (int32_t)lround(s * (pow(2, bits - 1) - 1));
      fwrite(&x, 1, bits / 8, f);
    }
  }
  fclose(f);
}

int main(int argc, char** argv) {
  std::string why;
  deckfmt::Head h;
  if (argc > 1) {  // a .wav of yours: just made, and its size said
    bool ok = deckfmt::convert(argv[1], argv[2], why, 0) && deckfmt::head(argv[2], h);
    printf("%s %s %u frames\n", ok ? "ok" : "FAILED", why.c_str(), ok ? h.frames : 0);
    return !ok;
  }
  for (int rate : {16000, 44100, 48000}) {
    for (int ch : {1, 2}) {
      for (int bits : {8, 16, 24, 32}) {
        make("build/t.wav", rate, ch, bits, 2.5);
        CHECK(deckfmt::convert("build/t.wav", "build/t.2t", why, 0));
        CHECK(deckfmt::head("build/t.2t", h));
        CHECK(h.frames == (uint32_t)(2.5 * DECK_RATE));
        FILE* f = fopen("build/t.2t", "rb");
        fseek(f, DECK_BLOCK, SEEK_SET);
        std::vector<uint8_t> b(DECK_BLOCK * h.blocks);
        CHECK(fread(b.data(), 1, b.size(), f) == b.size());
        fclose(f);
        double sig = 0, err = 0;
        for (int k = (int)h.blocks - 3; k > 0; k--) {  // (backwards: each block on its own)
          int16_t pcm[DECK_FRAMES * 2];
          deckfmt::decode(&b[k * DECK_BLOCK], pcm);
          for (int i = 0; i < DECK_FRAMES; i++) {
            for (int c = 0; c < 2; c++) {
              double s = wave((k * DECK_FRAMES + i) / (double)DECK_RATE, ch == 1 ? 0 : c) * 32767, e = pcm[i * 2 + c] - s;
              sig += s * s;
              err += e * e;
            }
          }
        }
        double snr = 10 * log10(sig / err);
        if (snr < 25) {
          printf("%d Hz, %d ch, %d bit: %.1f dB\n", rate, ch, bits, snr);
          CHECK(false);
        }
      }
    }
  }
  FILE* f = fopen("build/t.wav", "wb");
  fputs("not a wav at all, but long enough to be read as one", f);
  fclose(f);
  CHECK(!deckfmt::convert("build/t.wav", "build/t2.2t", why, 0) && why == "not a .wav");
  printf(bad ? "deckfmt: FAILED\n" : "deckfmt: ok\n");
  return bad;
}
