// MDJ's files (https://mdj.mlcmgmt.workers.dev), nothing to do with MIDI or the board (so they're tested on the
// computer: test/mdjfmt_test.cpp): what its "Prepare stick" page writes next to a track (.wave, .wvz, .meta, .txt) and
// MDJ.IDX, in the same formats (its src/waveform.js, writer.js, utils.js, MIT), from a .wav read once, a piece at a
// time. And what that page leaves to Mixxx: the tempo, the first beat and the key, found from the sound
#pragma once

#include <stdint.h>
#include <stdio.h>

#include <string>
#include <vector>

#define MDJ_COLS 240    // .wave: columns, of 3 bands
#define MDJ_CPS 100     // .wvz: columns a second
#define MDJ_TRACKS 256  // MDJ.IDX: at most
#define MDJ_NAME 63     // a file name in MDJ.IDX
#define MDJ_FIELD 23    // an artist, a title

namespace mdjfmt {
// a .wav's sound: where, and how it's kept
struct Wav {
  uint32_t rate, channels, bits, frames;
  long data;                  // where in the file
  std::string artist, title;  // its LIST INFO's, if it has one
};
bool openWav(FILE* f, Wav& out, std::string& why);
uint32_t zoomCols(const Wav& w);

// what MDJ knows about a track
struct Track {
  std::string artist, title, key;  // key: Camelot ("8A"), "" unknown
  double bpm = 0;                  // 0: unknown
  double first = 0;                // the first beat, in seconds
};

struct Analysis {
  std::vector<uint8_t> wave, wvz;  // the files
  double bpm = 0, first = 0;       // 0 BPM: none found
  std::string key;
  uint32_t seconds = 0;
};
// tempo: look for the tempo, the beat and the key too. progress: false from it stops (why is then "")
bool analyse(FILE* f, const Wav& w, bool tempo, Analysis& out, bool (*progress)(uint32_t done, uint32_t total), std::string& why);

std::string fold(const std::string& s, size_t max);   // ASCII only ("?" for the rest)
std::string clean(const std::string& s, size_t max);  // an artist or title, as the files have it
std::string meta(const Track& t);                     // a .meta ("": none)
std::string txt(const Track& t);                      // a .txt ("": none)
void readMeta(const std::string& text, Track& t);     // what they say, into t (what they don't say stays)
void readTxt(const std::string& text, Track& t);
std::string idxLine(const std::string& file, const Track& t, uint32_t seconds);
std::string index(std::vector<std::string> lines);
struct Entry {
  std::string file;
  Track track;
  uint32_t seconds;
};
std::vector<Entry> readIndex(const std::string& text);
// "Artist - Title.wav"
void fromName(const std::string& file, Track& t);
std::string camelot(int semitone, bool minor);  // C is 0
}  // namespace mdjfmt
