// SHRUB (Xfer Records: shrub.audio), through its editor's protocol (SysEx F0 22 24 35 <cmd> <count> ... F7, one request
// at a time, each answered once with cmd + 0x10 and the same count): its 128 presets, listed and loaded; all of them
// (with its wavetables, MIDI map and drum patterns) kept as a bank, and a bank back; and one sound as a file.
//
// The files are SHRUB's own, so its web editor opens them and its files go here too, in /shrub on the SD card:
//   .shrubbank  {"format": "shrub-bank", "version": 1, "name", "slots": [128: a record, or null for the factory preset],
//               "banks": [3: an image, or null], "midiMap": [{"cc", "nrpn"}], "drums"}
//   .shrub      {"format": "shrub-patch", "version": 2, "shrub", "name", "category", "patch", "lanes", "seqs", "drums",
//               "tables"}
// with the bytes in base64 (shrubfmt.h). The protocol isn't documented: it's what the web editor says and hears.
#pragma once

#include <stdint.h>

#include <string>
#include <vector>

#include "shrubfmt.h"

#define SHRUB_DIR "/shrub"
#define SHRUB_PROTOCOL 7  // the first with all that's used here

namespace shrub {
// what HELLO says
struct Info {
  std::string version;  // "2.18"
  int proto = 0;
};

struct Preset {
  std::string name;
  int category = 0;
  bool user = false;   // the user's own, not the factory preset
  bool lanes = false;  // it has sequences
};

// all of a bank
struct Bank {
  std::vector<uint8_t> slots[SHRUB_SLOTS];  // empty: the factory preset
  std::vector<uint8_t> tables[SHRUB_BANKS];
  bool hasTables[SHRUB_BANKS] = {};  // the file says what's in it (empty: nothing)
  std::vector<uint16_t> map;         // per CC, what it sets; empty: the file has none
  std::vector<uint8_t> drums;
  int used() const;
};

// a sound
struct Patch {
  std::string name, version;  // the SHRUB that wrote it
  int category = 0;
  std::vector<uint8_t> patch, seqs, drums;
  std::vector<std::string> tables;  // the user wavetables it plays
};

// the files in /shrub, by name
std::vector<std::string> banks();
std::vector<std::string> patches();
// a file, checked; false and why if it isn't a good one
bool readBank(const std::string& name, Bank& out, std::string& why);
bool readPatch(const std::string& name, Patch& out, std::string& why);
std::string summary(const Bank& b);   // "64 presets of its own, 2 wavetable banks, drums"
std::string summary(const Patch& p);  // "BASS, with sequences and drums"

typedef void (*Progress)(uint32_t done, uint32_t total);
// these block (a job's thread); each returns 0, or what went wrong. note: what to say when it went well ("" nothing)
const char* info(int d, Info& out, int tries = 2);
// its presets (SHRUB_SLOTS), and the one it plays (current)
const char* presets(int d, std::vector<Preset>& out, int& current);
const char* load(int d, int slot);
// all of it to a new bank file (its name into saved: prefix-N.shrubbank)
const char* backup(int d, std::string& saved, Progress p, const char* prefix = "bank", Bank* kept = 0);
// a bank file onto it, what differs: what it had is saved first (its name in savedFirst)
const char* restore(int d, const std::string& name, std::string& savedFirst, Progress p);
// the sound it plays to a new .shrub file, named as it is
const char* save(int d, std::string& saved, Progress p);
// a .shrub file onto it, to play: not in a slot yet (keep does that)
const char* play(int d, const std::string& name, std::string& note, Progress p);
// the sound it plays into a slot, under the name it has
const char* keep(int d, int slot, std::string& note);
}  // namespace shrub
