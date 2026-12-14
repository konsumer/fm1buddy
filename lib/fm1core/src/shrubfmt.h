// SHRUB's formats, nothing to do with MIDI (so they're tested on the computer: test/shrubfmt_test.cpp): what a preset
// slot holds, a patch's records, the sequences of a .shrub file, and the wavetable banks. The packing, numbers, CRC and
// base64 are the same as SLOOP's (sloopfmt.h)
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <string>
#include <vector>

#define SHRUB_SLOTS 128
#define SHRUB_BANKS 3          // of user wavetables
#define SHRUB_SEQS 27          // a preset's sequences
#define SHRUB_CATEGORIES 7     // BASS .. SYNTH
#define SHRUB_RECORD_MAX 1536  // the most a slot takes (and a sequence, and the drums)
#define SHRUB_FRAME 256        // the most of a patch, or of a wavetable bank, in one message
#define SHRUB_BANK_HEAD 224    // a wavetable bank's header; its data starts at SHRUB_BANK_DATA
#define SHRUB_BANK_DATA 512
#define SHRUB_BANK_MAX 0x14000

namespace shrubfmt {
extern const char* const CATEGORIES[SHRUB_CATEGORIES];

// a slot's record: its version, category, name (16), the patch's length and the patch, then its sequences and drums.
// False if it isn't one
bool record(const std::vector<uint8_t>& r, std::string& name, int& category);

// a patch is records: a parameter, a size, the value (a parameter past 254: 255, the size + 1, the parameter - 255).
// The patch in pieces of whole records, SHRUB_FRAME bytes at most each; false if it's damaged
bool pieces(const std::vector<uint8_t>& patch, std::vector<std::vector<uint8_t>>& out);
// the user wavetables a patch plays, by name
std::vector<std::string> tables(const std::vector<uint8_t>& patch);

// the sequences: one is 1, its tempo (2 bytes), its lanes; several are 2, the tempo, 0, how many, then for each its
// number, its size (a varint) and its lanes. Each as one alone, at its number (empty: none); false if it's damaged
bool splitSeqs(const std::vector<uint8_t>& in, std::vector<uint8_t> out[SHRUB_SEQS]);
std::vector<uint8_t> joinSeqs(const std::vector<uint8_t> seqs[SHRUB_SEQS]);

// a wavetable bank's image is whole (its magic, its length, its data's CRC)
bool bankGood(const std::vector<uint8_t>& image);

// a file's name from a preset's: no characters an SD card's file system won't have
std::string fileName(const std::string& preset);
// a is an older version than b ("2.9" than "2.18")
bool older(const std::string& a, const std::string& b);
}  // namespace shrubfmt
