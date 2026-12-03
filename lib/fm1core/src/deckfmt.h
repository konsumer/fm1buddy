// 2 TURN's tracks: a .wav made into blocks the FM-1 can play from anywhere in, kept beside it (NAME.wav.2t).
//
//   a header of 512 bytes: "2TRN", u32 version (1), u32 frames, u32 blocks, u32 the .wav's size, the rest 0
//   the blocks, 512 bytes each: for L then R, i16 the IMA predictor and u8 step index before its first frame, u8 0;
//   then 504 frames, a byte each: L's nibble low, R's high. 44.1 kHz, so 44.8 KB/s
//
// Every block is decoded on its own (2 TURN's src/deck.c does). Nothing here needs the board: test/deckfmt_test.cpp
#pragma once

#include <stdint.h>

#include <string>

#define DECK_BLOCK 512
#define DECK_FRAMES 504
#define DECK_RATE 44100

namespace deckfmt {
struct Head {
  uint32_t frames, blocks, wavSize;
};
// a .wav (PCM 8, 16, 24 or 32 bit, 1 or 2 channels, any rate up to 192 kHz) into out; false and why. more(done, total) is
// called now and then: false stops it (why is then empty)
bool convert(const std::string& wav, const std::string& out, std::string& why, bool (*more)(uint32_t, uint32_t));
// a .2t's header, if it's one and whole
bool head(const std::string& path, Head& h);
// a block's frames (L R L R ...)
void decode(const uint8_t* block, int16_t* pcm);
}  // namespace deckfmt
