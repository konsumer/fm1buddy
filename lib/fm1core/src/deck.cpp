#include "deck.h"

#include <dirent.h>
#include <fcntl.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <mutex>
#include <thread>

#include "catalog.h"
#include "deckfmt.h"
#include "hal.h"

#define T_TRACK 1
#define T_BLOCK 2

volatile bool deck::busy;
volatile uint32_t deck::done, deck::total;

static std::mutex lock;  // what's on the decks, and what's said
static struct {
  std::string file, path;
  deckfmt::Head head;
  uint16_t serial;
  bool say;  // the FM-1 is to hear of it
} decks[2];
static std::string last;
static bool serving;

std::vector<deck::Track> deck::tracks() {
  std::vector<Track> out;
  std::string dir = catalog::path(TRACKS_DIR);
  if (DIR* d = dir.empty() ? 0 : opendir(dir.c_str())) {
    while (dirent* e = readdir(d)) {
      std::string n = e->d_name;
      if (n[0] != '.' && n.size() > 4 && !strcasecmp(n.c_str() + n.size() - 4, ".wav")) {
        out.push_back({n, false});
      }
    }
    closedir(d);
  }
  for (Track& t : out) {
    struct stat st;
    deckfmt::Head h;
    t.ready = !stat((dir + "/" + t.file).c_str(), &st) && deckfmt::head(dir + "/" + t.file + ".2t", h) &&
              h.wavSize == (uint32_t)st.st_size;
  }
  std::sort(out.begin(), out.end(), [](const Track& a, const Track& b) { return strcasecmp(a.file.c_str(), b.file.c_str()) < 0; });
  return out;
}

std::string deck::said() {
  std::lock_guard<std::mutex> g(lock);
  return last;
}

std::string deck::on(int d) {
  std::lock_guard<std::mutex> g(lock);
  return decks[d & 1].file;
}

static bool send(uint32_t there, uint8_t what, int d, uint16_t serial, uint32_t arg, const void* p, uint32_t n) {
  struct {
    uint32_t magic;
    uint8_t what, deck;
    uint16_t serial;
    uint32_t arg, len;
    uint8_t data[DECK_BLOCK];
  } m = {0x4B4C4254, what, (uint8_t)d, serial, arg, n, {}};
  memcpy(m.data, p, n);
  while (!hal::streamSend(&m, 16 + n)) {
    if (hal::streamThere() != there) {
      return false;  // it went
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  return true;
}

// the blocks asked for, from the SD card: on a thread, for good
static void serve(void*) {
  static uint8_t buf[DECK_BLOCK * 8];  // (internal RAM: straight from the SD card)
  int fd[2] = {-1, -1};
  uint16_t opened[2] = {0, 0};
  uint32_t there = 0, sent = 0, saidAt = 0, slowest = 0;
  for (;;) {
    uint32_t now = hal::streamThere();
    if (now != there) {
      there = now;
      std::lock_guard<std::mutex> g(lock);
      decks[0].say = decks[1].say = true;  // (it's new there: it knows of none)
    }
    if (!there) {
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
      continue;
    }
    for (int d = 0; d < 2; d++) {
      uint8_t t[40] = {0};
      uint32_t n = 0;
      uint16_t serial;
      {
        std::lock_guard<std::mutex> g(lock);
        if (!decks[d].say) {
          continue;
        }
        decks[d].say = false;
        serial = decks[d].serial;
        if (!decks[d].file.empty()) {
          n = sizeof t;
          memcpy(t, &decks[d].head.frames, 4);
          memcpy(t + 4, &decks[d].head.blocks, 4);
          std::string name = decks[d].file.substr(0, decks[d].file.size() - 4);
          memcpy(t + 8, name.data(), std::min<size_t>(name.size(), 31));
        }
      }
      send(there, T_TRACK, d, serial, 0, t, n);
    }
    uint8_t q[64];
    if (!hal::streamRecv(q)) {
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
      continue;
    }
    uint32_t magic;
    memcpy(&magic, q, 4);
    int d = q[4], n = std::min<int>(q[5], 14);
    uint16_t serial = q[6] | q[7] << 8;
    if (magic != 0x51455254 || d > 1) {
      continue;
    }
    deckfmt::Head h;
    std::string path;
    {
      std::lock_guard<std::mutex> g(lock);
      if (decks[d].serial != serial || decks[d].file.empty()) {
        continue;  // (an earlier track's)
      }
      h = decks[d].head;
      path = decks[d].path;
    }
    if (opened[d] != serial || fd[d] < 0) {
      if (fd[d] >= 0) {
        close(fd[d]);
      }
      fd[d] = open(path.c_str(), O_RDONLY);
      opened[d] = serial;
    }
    uint32_t want[14];
    memcpy(want, q + 8, sizeof want);
    for (int k = 0; k < n && fd[d] >= 0;) {
      int run = 1;  // blocks in a row are read as one
      while (k + run < n && run < 8 && want[k + run] == want[k] + run) {
        run++;
      }
      if (want[k] >= h.blocks || run > (int)(h.blocks - want[k])) {
        k += run;
        continue;
      }
      uint32_t t = hal::millis();
      if (lseek(fd[d], DECK_BLOCK + (off_t)want[k] * DECK_BLOCK, SEEK_SET) < 0 || read(fd[d], buf, run * DECK_BLOCK) != run * DECK_BLOCK) {
        hal::log("deck: can't read block %u", (unsigned)want[k]);
        close(fd[d]);
        fd[d] = -1;
        break;
      }
      slowest = std::max(slowest, hal::millis() - t);
      for (int i = 0; i < run; i++) {
        send(there, T_BLOCK, d, serial, want[k] + i, buf + i * DECK_BLOCK, DECK_BLOCK);
      }
      sent += run;
      k += run;
    }
    if (hal::millis() - saidAt > 10000) {
      saidAt = hal::millis();
      hal::log("deck: %u blocks sent, slowest read %u ms", (unsigned)sent, (unsigned)slowest);
      slowest = 0;
    }
  }
}

static bool more(uint32_t at, uint32_t of) {
  static uint32_t idled;
  deck::done = at;
  deck::total = of;
  if (hal::millis() - idled > 100) {  // (it waits a tick: the board's idle task, which its watchdog watches)
    hal::idle();
    idled = hal::millis();
  }
  return true;
}

static int loadDeck;
static std::string loadFile;

static void loader(void*) {
  std::string wav = catalog::path(std::string(TRACKS_DIR "/") + loadFile), out = wav + ".2t", why;
  struct stat st;
  deckfmt::Head h;
  bool ok = !stat(wav.c_str(), &st) && deckfmt::head(out, h) && h.wavSize == (uint32_t)st.st_size;
  if (!ok) {
    uint32_t t = hal::millis();
    ok = deckfmt::convert(wav, out, why, more) && deckfmt::head(out, h);
    hal::log("deck: %s: %s in %u ms%s%s", loadFile.c_str(), ok ? "made ready" : "failed", (unsigned)(hal::millis() - t),
             why.empty() ? "" : ": ", why.c_str());
  }
  {
    std::lock_guard<std::mutex> g(lock);
    if (ok) {
      decks[loadDeck].file = loadFile;
      decks[loadDeck].path = out;
      decks[loadDeck].head = h;
      decks[loadDeck].serial++;
      decks[loadDeck].say = true;
    }
    last = ok ? "" : loadFile + ": " + (why.empty() ? "can't read it" : why);
  }
  deck::busy = false;
}

bool deck::load(int d, const std::string& file) {
  if (busy || d < 0 || d > 1) {
    return false;
  }
  if (!serving) {
    serving = true;
    hal::spawn(serve, 0, 8192, 3);
  }
  busy = true;
  done = total = 0;
  loadDeck = d;
  loadFile = file;
  hal::spawn(loader, 0, 8192);
  return true;
}
