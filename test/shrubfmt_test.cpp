// SHRUB's formats (shrubfmt.h): a slot's record, a patch in pieces, the wavetables it plays, its sequences apart and
// together again, and a wavetable bank's checks. Given .shrubbank slots as files (tools/unit-test.sh doesn't: they
// aren't ours to keep here), it checks those too
#include "shrubfmt.h"

#include <stdio.h>
#include <string.h>

#include "sloopfmt.h"

using namespace shrubfmt;
typedef std::vector<uint8_t> Bytes;

static int fails;

#define CHECK(c)                                     \
  do {                                               \
    if (!(c)) {                                      \
      printf("%s:%d: %s\n", __FILE__, __LINE__, #c); \
      fails++;                                       \
    }                                                \
  } while (0)

static void testRecord() {
  std::string name;
  int category = -1;
  Bytes r = {3, 1, 'A', 'C', 'I', 'D'};
  r.resize(18, 0);
  r.insert(r.end(), {3, 0, 10, 1, 99});  // a patch of 3 bytes
  CHECK(record(r, name, category) && name == "ACID" && category == 1);
  r[18] = 4;  // longer than there is
  CHECK(!record(r, name, category));
  r[18] = 3;
  r[0] = 4;  // version 4: the sequences' length after the patch
  CHECK(!record(r, name, category));
  r.insert(r.end(), {1, 0, 7, 5, 5});
  CHECK(record(r, name, category));
  r[0] = 5;
  CHECK(!record(r, name, category));
  CHECK(!record({}, name, category));
  r[0] = 2, r[1] = 1;
  CHECK(record(r, name, category) && category == 6);
}

static void testPatch() {
  Bytes p;
  for (int i = 0; i < 100; i++) {
    p.insert(p.end(), {(uint8_t)i, 2, 1, 2});
  }
  p.insert(p.end(), {255, 7, 316 - 255, 'F', 'J', 'W', 'P', 0, 0});
  p.insert(p.end(), {255, 7, 317 - 255, 'F', 'J', 'W', 'P', 0, 0});
  std::vector<Bytes> ps;
  CHECK(pieces(p, ps) && ps.size() == 2 && ps[0].size() == 256);
  Bytes all;
  for (Bytes& b : ps) {
    CHECK(b.size() <= SHRUB_FRAME);
    all.insert(all.end(), b.begin(), b.end());
  }
  CHECK(all == p);
  CHECK(tables(p) == std::vector<std::string>{"FJWP"});
  p.pop_back();
  CHECK(!pieces(p, ps));
  CHECK(pieces({}, ps) && ps.size() == 1 && ps[0].empty());
}

static void testSeqs() {
  Bytes out[SHRUB_SEQS], seqs[SHRUB_SEQS];
  seqs[0] = {1, 124, 0, 3, 9, 9};
  seqs[26] = Bytes(300, 7);
  seqs[26][0] = 1, seqs[26][1] = 124, seqs[26][2] = 0;
  Bytes all = joinSeqs(seqs);
  CHECK(all.size() == 5 + 2 + 3 + 3 + 297 && all[0] == 2 && all[1] == 124 && all[4] == 2);
  CHECK(splitSeqs(all, out));
  for (int k = 0; k < SHRUB_SEQS; k++) {
    CHECK(out[k] == seqs[k]);
  }
  CHECK(splitSeqs(seqs[0], out) && out[0] == seqs[0] && out[26].empty());
  CHECK(splitSeqs({}, out) && out[0].empty());
  for (size_t n = 1; n < all.size(); n++) {  // cut anywhere: never good
    CHECK(!splitSeqs(Bytes(all.begin(), all.begin() + n), out));
  }
  all[5] = 27;  // no such sequence
  CHECK(!splitSeqs(all, out));
  Bytes none[SHRUB_SEQS];
  CHECK(joinSeqs(none).empty());
}

static void testBank() {
  Bytes b(SHRUB_BANK_DATA + 544, 3);
  memcpy(b.data(), "SHWT", 4);
  uint32_t n = 544, crc = sloopfmt::crc32(b.data() + SHRUB_BANK_DATA, n);
  for (int i = 0; i < 4; i++) {
    b[16 + i] = (uint8_t)(n >> 8 * i), b[20 + i] = (uint8_t)(crc >> 8 * i);
  }
  CHECK(bankGood(b));
  b.back() ^= 1;
  CHECK(!bankGood(b));
  b.pop_back();
  CHECK(!bankGood(b));
  CHECK(!bankGood({}));
}

int main(int argc, char** argv) {
  testRecord();
  testPatch();
  testSeqs();
  testBank();
  CHECK(fileName("A/B: C  ") == "A_B_ C" && fileName("   ") == "preset" && fileName("") == "preset");
  CHECK(older("2.9", "2.18") && !older("2.18", "2.9") && !older("2.18", "2.18") && older("1.90", "2"));
  for (int i = 1; i < argc; i++) {  // a slot's record from a real bank: whole, its sequences the same put together again
    FILE* f = fopen(argv[i], "rb");
    Bytes r(4096);
    r.resize(f ? fread(r.data(), 1, r.size(), f) : 0);
    if (f)
      fclose(f);
    std::string name;
    int category;
    CHECK(record(r, name, category));
    size_t n = r[18] | r[19] << 8, at = 20 + n;
    std::vector<Bytes> ps;
    CHECK(pieces(Bytes(r.begin() + 20, r.begin() + at), ps));
    if (r[0] == 4) {
      size_t ln = r[at] | r[at + 1] << 8;
      Bytes lanes(r.begin() + at + 2, r.begin() + at + 2 + ln), out[SHRUB_SEQS];
      CHECK(splitSeqs(lanes, out));
      CHECK(lanes.empty() || lanes[0] != 2 || joinSeqs(out) == lanes);
    }
  }
  printf("shrubfmt: %s\n", fails ? "FAILED" : "ok");
  return fails != 0;
}
