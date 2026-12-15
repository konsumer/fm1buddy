// InfeKt's patch files (infektfmt.h): singles and their extensions made and read back, .syx and .mid and bare patches,
// Virus TI singles, backups, and the replies of its protocol. Given .syx or .mid files (tools/unit-test.sh doesn't: the
// factory banks aren't ours to keep here), it reads those too and says what's in them
#include "infektfmt.h"

#include <stdio.h>
#include <string.h>

using namespace infektfmt;

static int fails;

#define CHECK(c)                                     \
  do {                                               \
    if (!(c)) {                                      \
      printf("%s:%d: %s\n", __FILE__, __LINE__, #c); \
      fails++;                                       \
    }                                                \
  } while (0)

static Bytes patch(const char* name, uint8_t seed) {
  Bytes d(INFEKT_PATCH);
  for (int i = 0; i < INFEKT_PATCH; i++) {
    d[i] = (uint8_t)((i * 7 + seed) & 0x7F);
  }
  memset(&d[240], ' ', 10);
  memcpy(&d[240], name, strlen(name));
  return d;
}

static void add(Bytes& to, const Bytes& f) {
  to.insert(to.end(), f.begin(), f.end());
}

static void testSingle() {
  Bytes d = patch("LEAD 1", 3);
  Bytes f = single(d.data(), 12, 4);
  CHECK(f.size() == INFEKT_SINGLE && f[7] == 4 && f[8] == 12 && f.back() == 0xF7);
  uint32_t s = 0;
  for (int i = 5; i < 265; i++) {
    s += f[i];
  }
  CHECK(f[265] == (s & 0x7F));
  CHECK(nameOf(d.data()) == "LEAD 1");

  Bytes x = {1, 2, 3, 100, 64, 0, 0, 57, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 5};
  Bytes e = extension(x, 12, 4);
  int b, p;
  Bytes back;
  CHECK(parseExtension(e.data(), (uint32_t)e.size(), b, p, back) && b == 4 && p == 12 && back == x);
  e[e.size() - 2] ^= 1;  // its checksum wrong
  CHECK(!parseExtension(e.data(), (uint32_t)e.size(), b, p, back));
}

static void testParse() {
  File f;
  std::string why;
  Bytes x = {9, 9, 9};
  std::vector<Patch> ps(2);
  ps[0].data = patch("ONE", 1), ps[0].prog = 5, ps[0].bank = 3, ps[0].ext = x;
  ps[1].data = patch("TWO", 2), ps[1].prog = 6, ps[1].bank = 3;
  Bytes file = syx(ps);
  file.insert(file.begin() + 10, 0xF8);       // a clock byte in the middle: dropped
  add(file, {0xF0, 0x43, 0x10, 0x01, 0xF7});  // something else
  CHECK(parse(file, f, why));
  CHECK(f.patches.size() == 2 && f.other == 1 && f.damaged == 0);
  CHECK(f.patches[0].name == "ONE" && f.patches[0].prog == 5 && f.patches[0].ext == x);
  CHECK(f.patches[1].name == "TWO" && f.patches[1].ext.empty());

  // a checksum another editor wrote: still taken (all 7-bit), and said
  Bytes s = single(patch("ODD", 4).data(), 0);
  s[265] ^= 0x11;
  CHECK(parse(s, f, why) && f.patches.size() == 1 && f.patches[0].sumBad);
  // the sum taken from the 00 on: right
  s = single(patch("SUM", 4).data(), 0);
  s[265] = (s[265] + 0x54) & 0x7F;
  CHECK(parse(s, f, why) && !f.patches[0].sumBad);

  // bare patches
  Bytes raw = patch("RAW A", 1);
  add(raw, patch("RAW B", 2));
  CHECK(parse(raw, f, why) && f.patches.size() == 2 && f.patches[1].name == "RAW B" && f.patches[1].prog == 1);

  CHECK(!parse({0xF0, 0x43, 0xF7}, f, why) && !why.empty());
  CHECK(!parse({}, f, why));
}

// a type-0 MIDI file with these as F0 events, the second one split over an F7 continuation
static void testMid() {
  Bytes a = single(patch("MID A", 1).data(), 0), b = single(patch("MID B", 2).data(), 1);
  Bytes trk;
  auto vl = [&](uint32_t n) {
    Bytes o = {(uint8_t)(n & 0x7F)};
    while (n >>= 7) {
      o.insert(o.begin(), (uint8_t)(0x80 | (n & 0x7F)));
    }
    add(trk, o);
  };
  trk.push_back(0), trk.push_back(0xF0), vl((uint32_t)a.size() - 1), trk.insert(trk.end(), a.begin() + 1, a.end());
  trk.insert(trk.end(), {0, 0x90, 60, 100});  // a note between
  trk.push_back(10), trk.push_back(0xF0), vl(100), trk.insert(trk.end(), b.begin() + 1, b.begin() + 101);
  trk.push_back(10), trk.push_back(0xF7), vl((uint32_t)b.size() - 101), trk.insert(trk.end(), b.begin() + 101, b.end());
  trk.insert(trk.end(), {0, 0xFF, 0x2F, 0});
  Bytes m = {'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1, 1, 0xE0, 'M', 'T', 'r', 'k'};
  uint32_t n = (uint32_t)trk.size();
  m.insert(m.end(), {(uint8_t)(n >> 24), (uint8_t)(n >> 16), (uint8_t)(n >> 8), (uint8_t)n});
  add(m, trk);
  File f;
  std::string why;
  CHECK(parse(m, f, why) && f.patches.size() == 2 && f.patches[1].name == "MID B");
  m.resize(m.size() - 20);  // cut short
  CHECK(!parse(m, f, why));
}

static void testBig() {
  Bytes d = patch("TI SAW", 1), b2(256, 5);
  d[19] = 90, d[128 + 18] = 30, d[181] = 3;
  Bytes f = {0xF0, 0x00, 0x20, 0x33, 0x01, 0x00, 0x10, 0x01, 0x07};
  add(f, d);
  f.push_back(sum(f.data()));
  add(f, b2);
  f.push_back(0), f.push_back(0xF7);
  File out;
  std::string why;
  CHECK(f.size() == 524 && parse(f, out, why) && out.patches.size() == 1);
  const Patch& p = out.patches[0];
  CHECK(p.big && p.data[0] == 7 && p.data[19] == 0 && p.data[128 + 18] == 19 && p.data[181] == 64 && p.name == "TI SAW");
}

static void testBackup() {
  std::vector<Patch> ps(3);
  ps[0].data = patch("A1", 1), ps[0].bank = bankByte(0), ps[0].prog = 0;
  ps[1].data = patch("C9", 2), ps[1].bank = bankByte(2), ps[1].prog = 8;
  ps[2].data = patch("A5", 3), ps[2].bank = bankByte(0), ps[2].prog = 4;
  File f;
  std::string why;
  CHECK(parse(syx(ps), f, why));
  std::vector<const Patch*> banks[INFEKT_BANKS];
  CHECK(backup(f, banks, why) && banks[0].size() == 2 && banks[2].size() == 1 && banks[1].empty());
  CHECK(banks[0][0]->name == "A1" && banks[0][1]->name == "A5" && banks[2][0]->prog == 8);
  ps[2].prog = 0;  // A001 twice
  CHECK(parse(syx(ps), f, why) && !backup(f, banks, why));
  ps[2].bank = 1;  // a plain export: not a backup
  CHECK(parse(syx(ps), f, why) && !backup(f, banks, why));
  CHECK(slotName(2, 8) == "C009");
}

static void testProtocol() {
  Bytes m = message(0x02, {1, 0, 200});
  CHECK(m == Bytes({0xF0, 0x7D, 0x42, 0x55, 0x02, 1, 0, 200 & 0x7F, 0xF7}));
  uint8_t cmd;
  Bytes a;
  Bytes r = {0xF0, 0x7D, 0x42, 0x55, 0x41, 4, 0xF7};
  CHECK(reply(r.data(), (uint32_t)r.size(), cmd, a) && cmd == 0x41 && a == Bytes({4}));
  r[2] = 0x49;
  CHECK(!reply(r.data(), (uint32_t)r.size(), cmd, a));

  Bytes n = {2, 1, 0};  // bank C, part 1
  for (int k = 0; k < 32; k++) {
    n.push_back(k == 3 || k == 7);
    const char* s = k == 3 ? "PAD 3     " : k == 7 ? "          "
                                                   : "\0\0\0\0\0\0\0\0\0\0";
    n.insert(n.end(), s, s + 10);
  }
  int bank, part;
  std::vector<std::string> out;
  CHECK(names(n, bank, part, out) && bank == 2 && part == 1 && out.size() == 32);
  CHECK(out[3] == "PAD 3" && out[7] == "(no name)" && out[0].empty());
  n[2] = 2;  // no such bank
  CHECK(!names(n, bank, part, out));
  CHECK(fileName("A/B: C?") == "A_B_ C_" && fileName("  ") == "patch");
}

int main(int argc, char** argv) {
  testSingle();
  testParse();
  testMid();
  testBig();
  testBackup();
  testProtocol();
  for (int i = 1; i < argc; i++) {
    FILE* f = fopen(argv[i], "rb");
    if (!f) {
      printf("%s: can't read it\n", argv[i]);
      fails++;
      continue;
    }
    Bytes b;
    for (int c; (c = fgetc(f)) != EOF;) {
      b.push_back((uint8_t)c);
    }
    fclose(f);
    File out;
    std::string why;
    std::vector<const Patch*> banks[INFEKT_BANKS];
    if (!parse(b, out, why)) {
      printf("%s: %s\n", argv[i], why.c_str());
      fails++;
      continue;
    }
    // what it says is what it has: made again, it's the same patches
    File again;
    CHECK(parse(syx(out.patches), again, why) && again.patches.size() == out.patches.size());
    printf("%s: %u patches (%s first), %d other, %d damaged%s\n", argv[i], (unsigned)out.patches.size(),
           out.patches[0].name.c_str(), out.other, out.damaged, backup(out, banks, why) ? ", a backup" : "");
  }
  printf(fails ? "%d failed\n" : "infektfmt: all good\n", fails);
  return fails ? 1 : 0;
}
