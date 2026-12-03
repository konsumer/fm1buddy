// MDJ's files (mdjfmt.cpp): the texts as its "Prepare stick" page makes them, and the tempo, beat and key of made-up
// tracks. tools/unit-test.sh builds and runs it. "mdjfmt_test FILE.wav" writes FILE.wav's .wave and .wvz next to it
#include "mdjfmt.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static int fails;

#define CHECK(c)                                     \
  do {                                               \
    if (!(c)) {                                      \
      printf("%s:%d: %s\n", __FILE__, __LINE__, #c); \
      fails++;                                       \
    }                                                \
  } while (0)

bool roomFor(size_t) {
  return true;
}

using namespace mdjfmt;

static void put(std::vector<uint8_t>& o, uint32_t v, int n) {
  for (int i = 0; i < n; i++) {
    o.push_back((uint8_t)(v >> (8 * i)));
  }
}

// a kick on each beat from first on, hats between, and a chord (MIDI notes)
static FILE* track(double bpm, double first, double seconds, uint32_t rate, int bits, std::vector<int> chord, bool info = false) {
  std::vector<uint8_t> o;
  uint32_t n = (uint32_t)(seconds * rate), size = n * 2 * bits / 8;
  o.insert(o.end(), {'R', 'I', 'F', 'F'});
  put(o, 36 + size, 4);
  o.insert(o.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '});
  put(o, 16, 4), put(o, 1, 2), put(o, 2, 2), put(o, rate, 4), put(o, rate * 2 * bits / 8, 4), put(o, 2 * bits / 8, 2), put(o, bits, 2);
  if (info) {
    o.insert(o.end(), {'L', 'I', 'S', 'T'});
    put(o, 4 + 8 + 4 + 8 + 4, 4);
    o.insert(o.end(), {'I', 'N', 'F', 'O', 'I', 'A', 'R', 'T'});
    put(o, 3, 4);
    o.insert(o.end(), {'M', 'e', 0, 0, 'I', 'N', 'A', 'M'});
    put(o, 4, 4);
    o.insert(o.end(), {'S', 'o', 'n', 'g'});
  }
  o.insert(o.end(), {'d', 'a', 't', 'a'});
  put(o, size, 4);
  srand(1);
  for (uint32_t i = 0; i < n; i++) {
    double t = (double)i / rate, x = 0, beat = (t - first) * bpm / 60;
    if (beat >= 0) {
      double since = (beat - floor(beat)) * 60 / bpm, half = fmod(beat + 0.5, 1) * 60 / bpm;
      x += 0.6 * sin(2 * M_PI * (50 * since + 4 * (1 - exp(-since * 30)))) * exp(-since * 12);
      x += 0.1 * ((rand() % 2000) / 1000.0 - 1) * exp(-half * 60);
    }
    for (int c : chord) {
      x += 0.08 * sin(2 * M_PI * 440 * pow(2, (c - 69) / 12.0) * t);
    }
    double full = pow(2, bits - 1) - 1;
    int32_t v = (int32_t)(x * full * 0.9);
    put(o, bits == 8 ? v + 128 : v, bits / 8), put(o, bits == 8 ? v + 128 : v, bits / 8);
  }
  FILE* f = tmpfile();
  fwrite(o.data(), 1, o.size(), f);
  return f;
}

static void beat(double bpm, double first, double seconds, uint32_t rate, int bits, std::vector<int> chord, const char* key) {
  FILE* f = track(bpm, first, seconds, rate, bits, chord, true);
  Wav w;
  std::string why;
  Analysis a;
  CHECK(openWav(f, w, why) && w.rate == rate && w.artist == "Me" && w.title == "Song");
  CHECK(analyse(f, w, true, a, 0, why));
  CHECK(a.wave.size() == 720 && a.wvz.size() == 16 + 3 * zoomCols(w));
  double off = fabs(a.first - fmod(first, 60 / bpm));
  off = std::min(off, 60 / bpm - off);
  printf("%.3f BPM, first %.3f: found %.3f, %.3f, key %s\n", bpm, first, a.bpm, a.first, a.key.c_str());
  CHECK(fabs(a.bpm - bpm) < 0.02);
  CHECK(off < 0.012);
  CHECK(a.key == key);
  fclose(f);
}

int main(int argc, char** argv) {
  if (argc > 1) {
    FILE* f = fopen(argv[1], "rb");
    Wav w;
    std::string why;
    Analysis a;
    if (!f || !openWav(f, w, why) || !analyse(f, w, true, a, 0, why)) {
      printf("%s\n", why.c_str());
      return 1;
    }
    printf("%.3f BPM, first %.3f, key %s, %u s\n", a.bpm, a.first, a.key.c_str(), (unsigned)a.seconds);
    for (auto& p : {std::make_pair(".wave", &a.wave), std::make_pair(".wvz", &a.wvz)}) {
      FILE* o = fopen((std::string(argv[1]) + p.first).c_str(), "wb");
      fwrite(p.second->data(), 1, p.second->size(), o);
      fclose(o);
    }
    return 0;
  }
  Track t;
  t.artist = "  Bj\xC3\xB6rk = \t\n x  and then some more words";
  t.title = "Song";
  t.bpm = 122;
  t.first = 0.0154;
  t.key = "8A";
  CHECK(clean(t.artist, 23) == "Bj?rk -   x  and then s");
  CHECK(meta(t) == "artist=Bj?rk -   x  and then s\ntitle=Song\nbpm=122.000\nkey=8A\n");
  CHECK(txt(t) == "bpm = 122.000\nfirst_beat = 0.015\n");
  Track back;
  readMeta(meta(t), back);
  readTxt("bpm = 121.500\r\nfirst_beat = 0.015\r\n", back);
  CHECK(back.title == "Song" && back.key == "8A" && back.bpm == 121.5 && back.first == 0.015);
  CHECK(meta(Track()) == "" && txt(Track()) == "");
  std::string idx = index({idxLine("b.wav", t, 61), idxLine("A.wav", Track(), 5)});
  CHECK(idx == "MDJ-IDX 1\nA.wav\t\t\t0\t\t5\t0.000\nb.wav\tBj?rk -   x  and then s\tSong\t122.000\t8A\t61\t0.015\n");
  auto es = readIndex(idx);
  CHECK(es.size() == 2 && es[0].file == "A.wav" && es[0].seconds == 5 && es[1].track.bpm == 122 && es[1].track.key == "8A");
  Track n;
  fromName("Some One - A Song.wav", n);
  CHECK(n.artist == "Some One" && n.title == "A Song");
  CHECK(camelot(0, false) == "8B" && camelot(9, true) == "8A" && camelot(6, true) == "11A" && camelot(7, false) == "9B");

  beat(128, 0.2, 60, 44100, 16, {57, 60, 64, 69}, "8A");
  beat(174, 0.05, 40, 48000, 24, {60, 64, 67, 72}, "8B");
  beat(121.37, 0.31, 90, 44100, 16, {62, 65, 69}, "7A");
  beat(90, 0.5, 60, 22050, 8, {55, 59, 62}, "9B");
  beat(140, 0, 30, 96000, 32, {64, 67, 71}, "9A");

  FILE* f = tmpfile();
  fwrite("RIFFxxxxWAVE is not all of one, though it is long enough", 1, 56, f);
  Wav w;
  std::string why;
  CHECK(!openWav(f, w, why) && !why.empty());
  if (!fails) {
    printf("mdjfmt: ok\n");
  }
  return fails;
}
