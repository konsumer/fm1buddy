// 2 TURN (the two-deck FM-1 firmware), from here: its tracks are .wav files in /TRACKS, made ready once (deckfmt.h),
// and sent to it a block at a time as it asks for them, over its stream (hal.h). It plays and keeps what's near.
//
// To it: u32 "TBLK", u8 what, u8 deck, u16 serial, u32 arg, u32 length, then the data (whole words):
//   1 TRACK  a track is on the deck: u32 frames, u32 blocks, 32 bytes of name (0s after). Length 0: none
//   2 BLOCK  block arg of it: 512 bytes
// From it, 64 bytes: u32 "TREQ", u8 deck, u8 how many, u16 serial, up to 14 u32 block numbers (the soonest needed
// first). The serial is the track's, another for each one put on: late answers are known by it
#pragma once

#include <stdint.h>

#include <string>
#include <vector>

#define TRACKS_DIR "/TRACKS"

namespace deck {
struct Track {
  std::string file;  // in TRACKS_DIR
  bool ready;
};
std::vector<Track> tracks();
// file onto the deck (0 or 1), made ready first if it isn't: on a thread. False: busy
bool load(int deck, const std::string& file);
extern volatile bool busy;             // load is at it
extern volatile uint32_t done, total;  // how far
std::string said();                    // what it came to
std::string on(int deck);              // the file on it
}  // namespace deck
