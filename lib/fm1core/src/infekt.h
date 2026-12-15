// InfeKt-FM1 (J0KERPACK: github.com/j0kerpack/InfeKt-FM1), through the protocol of its own web page (SysEx F0 7D 42 55
// <cmd> ... F7, one request at a time, each answered once; the firmware's app.c and patchx.c describe it): the names in
// its six banks, all of them kept as a backup and a backup back, Virus or InfeKt patches from a file into a bank, one
// to play, and the sound it plays kept as a file.
//
// The files are InfeKt's own (infektfmt.h), so its web page's patch manager opens them, and its files (and Virus
// banks) go here too, in /infekt on the SD card: .syx or .mid.
#pragma once

#include <stdint.h>

#include <string>
#include <vector>

#include "infektfmt.h"

#define INFEKT_DIR "/infekt"
#define INFEKT_PROTOCOL 4  // its hello's version: the first with the names and six banks (InfeKt 1.18C30)

namespace infekt {
// a file in /infekt, by name (.syx, .mid)
std::vector<std::string> files();
// a file, read; false and why if it has no patches
bool read(const std::string& name, infektfmt::File& out, std::string& why);
// "A backup: banks A, B (200 patches)", "48 patches"
std::string summary(const infektfmt::File& f);
// where load puts a file's patches: their own slots when each has another, else one after another from 001 (at most
// 128: the slot of each, -1 for those that don't fit)
std::vector<int> slots(const infektfmt::File& f);

typedef void (*Progress)(uint32_t done, uint32_t total);
// these block (a job's thread); each returns 0, or what went wrong
// its hello's version (0: it didn't answer)
const char* info(int d, int& version, int tries = 2);
// bank 0..5's names ("" an empty slot)
const char* names(int d, int bank, std::vector<std::string>& out);
// all its banks to a new backup file (its name into saved: prefix-N.syx); "" saved if they're all empty
const char* backup(int d, std::string& saved, Progress p, const char* prefix = "backup");
// a backup file onto it (the slots it has; the others stay as they are): its banks are backed up first (savedFirst)
const char* restore(int d, const std::string& name, std::string& savedFirst, Progress p);
// a file's patches into bank 0..5 (slots()): its banks are backed up first (savedFirst)
const char* load(int d, const std::string& name, int bank, std::string& savedFirst, Progress p);
// a file's patch k to play (its SAVE keeps it)
const char* play(int d, const std::string& name, int k);
// the sound it plays to a new .syx file, named as it is
const char* save(int d, std::string& saved);
}  // namespace infekt
