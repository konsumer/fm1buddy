// MDJ (https://mdj.mlcmgmt.workers.dev), a two-deck DJ firmware: it plays the tracks on a USB stick, so it's the USB
// host, and only says who it is over USB MIDI in its update mode ("MDJ FM-1": which keys get there isn't known. REC at power-on gave a dark screen and nothing here). What its "Prepare stick" page
// does on a computer is done here on the SD card's .wav files (mdjfmt.h), in /TRACKS and the card's root: the card is
// then its stick, in fm1buddy (USB disk for the FM-1: hal.h stickMode) or in a card reader.
#pragma once

#include <stdint.h>

#include <atomic>
#include <string>
#include <vector>

#include "mdjfmt.h"

#define MDJ_DIR "/TRACKS"
#define MDJ_INDEX "/MDJ.IDX"

namespace mdj {
// device d is one running MDJ, by its USB name; and its version ("0.37") if it has said it
bool is(int d);
std::string version(int d);
// a package's file name is MDJ's: it won't be back on USB MIDI once it's installed
bool package(const char* path);
// one is on the hub now (in its update mode), or the SD card has its tracks. Nothing is remembered: firmwares change
bool there();

struct File {
  std::string name, dir;  // dir: MDJ_DIR or "" (the root)
  uint32_t size;
  bool wav;    // else .mp3: played by MDJ, but not prepared here
  bool ready;  // it has its waveforms
  mdjfmt::Track track;
  uint32_t seconds;
};
// the tracks on the SD card, by name, as the index knows them
std::vector<File> list();
// what its .txt and .meta say (the first wins, as on MDJ)
void details(File& f);

extern std::atomic<bool> cancel;  // prepare stops
// these block (a job's thread): the .wav files that need it (or only this one, again, its tempo and key too), then the
// index. made: how many. bad: those that couldn't be. 0 or an error
const char* prepare(const std::string& only, int& made, std::string& bad, void (*progress)(uint32_t done, uint32_t total),
                    void (*at)(const std::string& name));
// a track's tempo, beat and key changed: its files and the index. 0 or an error
const char* save(const File& f);
}  // namespace mdj
