// InfeKt-FM1's patch files, nothing to do with MIDI (so they're tested on the computer: test/infektfmt_test.cpp). As its
// firmware (cleaner/fm1/app.c, patchx.c) and its web page (app.html's bank core) read and write them:
//
//   a single  F0 00 20 33 01 dd 10 bb pp <256 bytes> cs F7    (the classic Virus single dump: 267 bytes; cs is the sum of
//             dd .. the last data byte, & 7F; the name is bytes 240..249)
//   its extension, right after it, when the patch has one (the shimmer's settings, which the 256 bytes have no room for):
//             F0 7D 49 58 01 bb pp n x0 .. x(n-1) cs F7       (cs = (01 + bb + pp + n + x..) & 7F)
//
// A file is these in a .syx, the same as F0 events in a .mid, or bare 256-byte patches. The 512-byte singles of the Virus
// TI are taken as InfeKt's page takes them: their first block, with the few values InfeKt can't play changed.
//
// A backup of its banks is a file whose every single says where it goes: its bank byte 3..8 for banks A..F, its program
// the slot (InfeKt's page writes and restores these: "Back up all banks").
#pragma once

#include <stdint.h>

#include <string>
#include <vector>

#define INFEKT_SLOTS 128
#define INFEKT_BANKS 6     // A..F (the firmware's C..H)
#define INFEKT_PATCH 256   // a patch's bytes
#define INFEKT_SINGLE 267  // a single dump's
#define INFEKT_EXT_MAX 64  // an extension's bytes, at most
#define INFEKT_EDIT 0x7F   // a request's bank for the edit buffer (the sound it plays)

namespace infektfmt {
typedef std::vector<uint8_t> Bytes;

struct Patch {
  Bytes data;           // INFEKT_PATCH
  Bytes ext;            // its extension's bytes (empty: none)
  int bank = 1;         // its bank byte
  int prog = 0;         // its program number
  bool sumBad = false;  // its checksum was wrong (it's still taken, its bytes all 7-bit: some editors write their own)
  bool big = false;     // a Virus TI single, made one of ours
  std::string name;
};

struct File {
  std::vector<Patch> patches;
  int other = 0;       // SysEx that isn't a single or an extension
  int damaged = 0;     // singles left out: a wrong checksum and bytes that aren't 7-bit
  bool multi = false;  // a multi dump's singles (the same sound once)
};

// a patch's name (bytes 240..249), trailing spaces gone
std::string nameOf(const uint8_t* data);
// the checksum of a single (dd .. the last data byte)
uint8_t sum(const uint8_t* single);
Bytes single(const uint8_t* data, int prog, int bank = 1);
Bytes extension(const Bytes& x, int prog, int bank = 1);
// an extension frame: its bank, program and bytes; false if it isn't a whole one
bool parseExtension(const uint8_t* f, uint32_t n, int& bank, int& prog, Bytes& x);

// the patches in a file's bytes (.syx, .mid, or bare 256-byte patches); false and why if there are none
bool parse(const Bytes& bytes, File& out, std::string& why);
// patches as a .syx: each single, then its extension if it has one
Bytes syx(const std::vector<Patch>& patches);

// a backup: its patches by bank (0..5) and slot, each place once. False and why if the file isn't one
bool backup(const File& f, std::vector<const Patch*> banks[INFEKT_BANKS], std::string& why);
// the bank byte of bank 0..5 in a backup
inline int bankByte(int bank) {
  return bank + 3;
}
inline char letter(int bank) {
  return (char)('A' + bank);
}
// "C012"
std::string slotName(int bank, int slot);

// the firmware's own messages: F0 7D 42 55 cmd args F7
Bytes message(uint8_t cmd, const Bytes& args = {});
// a reply to one: its command and arguments; false if it isn't one
bool reply(const uint8_t* f, uint32_t n, uint8_t& cmd, Bytes& args);
// a part of a bank's names (reply 54): part 0..3, its 32 names ("" an empty slot); false if it isn't one
bool names(const Bytes& args, int& bank, int& part, std::vector<std::string>& out);

// a file's name from a patch's: no characters an SD card's file system won't have
std::string fileName(const std::string& patch);
}  // namespace infektfmt
