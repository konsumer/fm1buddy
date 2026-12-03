// MDJ (from Manager, with one on the hub, or its tracks on the SD card: mdj.h): its tracks on the SD card made ready as its "Prepare stick" page
// does, their tempo, beat and key changed, the card as its USB stick, and a DJ controller for it (page_deck.cpp)
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "hal.h"
#include "jobs.h"
#include "mdj.h"
#include "ui_priv.h"

using namespace ui;

static void trackPage(lv_obj_t* page);
static void modePage(lv_obj_t* page);

static std::vector<mdj::File> files;
static mdj::File track;
static bool edited;
static lv_obj_t *status, *bar, *readout;

static bool working() {
  return jobs::running && jobs::kind == jobs::MDJ_PREPARE;
}

static lv_obj_t* wrapped(lv_obj_t* body, const char* text, uint32_t c) {
  lv_obj_t* l = label(body, text, &lv_font_montserrat_12, c);
  lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(l, LV_PCT(100));
  return l;
}

static void showProgress() {
  if (!status) {
    return;
  }
  bool on = working();
  lv_obj_update_flag(status, LV_OBJ_FLAG_HIDDEN, !on);
  lv_obj_update_flag(bar, LV_OBJ_FLAG_HIDDEN, !on);
  if (on) {
    uint32_t t = jobs::total, d = jobs::done;
    lv_label_set_text(status, jobs::status().c_str());
    lv_bar_set_value(bar, t ? (int32_t)((uint64_t)d * 100 / t) : 0, LV_ANIM_OFF);
  }
}

static void progressBox(lv_obj_t* body) {
  status = label(body, "", &lv_font_montserrat_12, theme().accent);
  lv_label_set_long_mode(status, LV_LABEL_LONG_DOT);
  lv_obj_set_width(status, LV_PCT(100));
  bar = lv_bar_create(body);
  lv_obj_set_size(bar, LV_PCT(100), 8);
  lv_bar_set_range(bar, 0, 100);
}

static void toastJob() {
  toast(jobs::ok ? jobs::saved.c_str() : jobs::error.c_str(), !jobs::ok);
}

static void listDone() {
  if (jobs::kind == jobs::MDJ_PREPARE) {
    toastJob();
    go(mdjPage);
  }
}

static void prepareTapped(lv_event_t*) {
  if (working()) {
    mdj::cancel = true;
    return;
  }
  if (!jobs::mdjPrepare()) {
    toast("Busy: try again in a moment.", true);
    return;
  }
  go(mdjPage);
}

static void openTrack(lv_event_t* e) {
  if (working()) {
    return;
  }
  track = *(mdj::File*)lv_event_get_user_data(e);
  mdj::details(track);
  edited = false;
  go(trackPage);
}

static void to(lv_event_t* e) {
  go((Builder)lv_event_get_user_data(e));
}

static std::string summary(const mdj::File& f) {
  if (!f.ready) {
    return f.wav ? "new" : "mp3: not made ready here";
  }
  char s[48];
  snprintf(s, sizeof s, "%.1f  %s  %u:%02u", f.track.bpm, f.track.key.c_str(), (unsigned)(f.seconds / 60), (unsigned)(f.seconds % 60));
  return f.track.bpm > 0 ? s : "no BPM";
}

void ui::mdjPage(lv_obj_t* page) {
  const Theme& t = theme();
  header(page, "MDJ", soundsPage);
  lv_obj_t* body = scroller(page);
  lv_obj_set_style_pad_row(body, 4, 0);
  status = bar = 0;

  int d = soundsDev();
  if (d >= 0 && mdj::is(d)) {
    wrapped(body,
            ("MDJ " + mdj::version(d) + " is on USB MIDI: to play from its stick, switch it off and on.").c_str(),
            t.accent);
  }
  auto nav = [&](const char* name, const char* note, Builder b) {
    lv_obj_t* r = listRow(body, to, (void*)b);
    label(r, name, &lv_font_montserrat_16, t.text);
    lv_obj_t* v = line(r, note, &lv_font_montserrat_12, t.dim);
    lv_obj_set_style_text_align(v, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_flex_grow(v, 1);
    label(r, LV_SYMBOL_RIGHT, &lv_font_montserrat_14, t.dim);
  };
  nav(LV_SYMBOL_PLAY "  MDJ mode", "its stick and controller", modePage);

  if (!hal::sd()) {
    wrapped(body, "No SD card.", t.knob[0]);
    return;
  }
  files = working() ? files : mdj::list();
  int fresh = 0, count = (int)files.size();
  for (auto& f : files) {
    fresh += f.wav && !f.ready;
  }
  lv_obj_t* row = box(body, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_top(row, 4, 0);
  char s[64];
  snprintf(s, sizeof s, fresh ? LV_SYMBOL_REFRESH "  Make %d ready" : LV_SYMBOL_REFRESH "  Check the tracks", fresh);
  lv_obj_t* b = button(row, working() ? LV_SYMBOL_STOP "  Stop" : s, prepareTapped);
  if (fresh) {
    lv_obj_add_state(b, LV_STATE_CHECKED);
  }
  progressBox(body);

  snprintf(s, sizeof s, "Tracks (%d)", count);
  label(body, s, &lv_font_montserrat_14, t.text);
  for (int i = 0; i < count && i < MDJ_TRACKS; i++) {
    lv_obj_t* r = listRow(body, files[i].wav || files[i].ready ? openTrack : 0, &files[i]);
    lv_obj_t* l = line(r, files[i].name.c_str(), &lv_font_montserrat_14, t.text);
    lv_obj_set_flex_grow(l, 1);
    label(r, summary(files[i]).c_str(), &lv_font_montserrat_12, files[i].ready ? t.dim : t.accent);
  }
  if (count > MDJ_TRACKS) {
    wrapped(body, "MDJ lists 256 tracks at most: the rest aren't shown.", t.knob[0]);
  }
  wrapped(body,
          "Put .wav files (44.1 kHz is best) in " MDJ_DIR
          " on the SD card. Making them ready finds the tempo, the beat and "
          "the key, and draws the waveforms: what MDJ's \"Prepare stick\" page and Mixxx do. A tempo a track already has "
          "is kept.",
          t.dim);
  showProgress();
  tick = showProgress;
  jobDone = listDone;
}

// ------------------------------------------------------------------------------------------ a track ---
static void showTrack() {
  char s[96];
  snprintf(s, sizeof s, "%.3f BPM   beat at %.3f s   %s", track.track.bpm, track.track.first,
           track.track.key.empty() ? "no key" : track.track.key.c_str());
  lv_label_set_text(readout, s);
}

enum Edit { HALF,
            TWICE,
            BPM_DOWN,
            BPM_UP,
            BEAT_BACK,
            BEAT_ON,
            MS_BACK,
            MS_ON };

static void editTapped(lv_event_t* e) {
  mdjfmt::Track& t = track.track;
  double beat = t.bpm > 0 ? 60 / t.bpm : 0.5;
  switch ((Edit)(intptr_t)lv_event_get_user_data(e)) {
    case HALF:
      t.bpm = t.bpm / 2 >= 30 ? t.bpm / 2 : t.bpm;
      break;
    case TWICE:
      t.bpm = t.bpm * 2 <= 300 ? t.bpm * 2 : t.bpm;
      break;
    case BPM_DOWN:
      t.bpm = fmax(t.bpm - 0.1, 30);
      break;
    case BPM_UP:
      t.bpm = t.bpm > 0 ? fmin(t.bpm + 0.1, 300) : 120;  // (none yet: somewhere to start)
      break;
    case BEAT_BACK:
      t.first -= beat;
      break;
    case BEAT_ON:
      t.first += beat;
      break;
    case MS_BACK:
      t.first -= 0.005;
      break;
    case MS_ON:
      t.first += 0.005;
      break;
  }
  if (t.first < 0) {
    t.first = 0;
  }
  if (track.seconds && t.first > track.seconds) {
    t.first = track.seconds;
  }
  edited = true;
  showTrack();
}

static void keyPicked(lv_event_t* e) {
  int k = (int)lv_dropdown_get_selected((lv_obj_t*)lv_event_get_target(e));
  track.track.key = k ? std::to_string((k + 1) / 2) + (k % 2 ? "A" : "B") : "";
  edited = true;
  showTrack();
}

static void saveTapped(lv_event_t*) {
  if (jobs::running) {
    toast("Busy: try again in a moment.", true);
    return;
  }
  const char* e = mdj::save(track);
  toast(e ? e : "Saved.", e != 0);
  if (!e) {
    go(mdjPage);
  }
}

static void againTapped(lv_event_t*) {
  if (!jobs::mdjPrepare(track.dir + "/" + track.name)) {
    toast("Busy: try again in a moment.", true);
  }
  showProgress();
}

static void trackDone() {
  if (jobs::kind != jobs::MDJ_PREPARE) {
    return;
  }
  toastJob();
  for (auto& f : mdj::list()) {
    if (f.name == track.name && f.dir == track.dir) {
      track = f;
      mdj::details(track);
    }
  }
  go(trackPage);
}

static void trackPage(lv_obj_t* page) {
  const Theme& t = theme();
  header(page, track.name.c_str(), mdjPage);
  lv_obj_t* body = scroller(page);
  lv_obj_set_style_pad_row(body, 6, 0);
  status = bar = 0;
  std::string who = track.track.artist + (track.track.artist.empty() || track.track.title.empty() ? "" : " - ") + track.track.title;
  if (!who.empty()) {
    wrapped(body, who.c_str(), t.dim);
  }
  readout = wrapped(body, "", t.accent);
  lv_obj_set_style_text_font(readout, &lv_font_montserrat_14, 0);
  showTrack();
  if (track.ready) {
    auto row = [&](const char* name, std::initializer_list<std::pair<const char*, Edit>> bs) {
      lv_obj_t* r = box(body, LV_FLEX_FLOW_ROW);
      lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
      lv_obj_set_style_pad_column(r, 4, 0);
      lv_obj_t* l = label(r, name, &lv_font_montserrat_12, t.dim);
      lv_obj_set_width(l, 34);
      for (auto& b : bs) {
        lv_obj_t* o = button(r, b.first, editTapped, (void*)(intptr_t)b.second);
        lv_obj_set_style_pad_hor(o, 6, 0);
        lv_obj_add_event_cb(o, editTapped, LV_EVENT_LONG_PRESSED_REPEAT, (void*)(intptr_t)b.second);
      }
    };
    row("BPM", {{"/2", HALF}, {"x2", TWICE}, {"-0.1", BPM_DOWN}, {"+0.1", BPM_UP}});
    row("Beat", {{"-1", BEAT_BACK}, {"-5ms", MS_BACK}, {"+5ms", MS_ON}, {"+1", BEAT_ON}});
    lv_obj_t* r = box(body, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(r, 4, 0);
    lv_obj_t* l = label(r, "Key", &lv_font_montserrat_12, t.dim);
    lv_obj_set_width(l, 34);
    std::string keys = "none";
    int sel = 0;
    for (int k = 1; k <= 24; k++) {
      std::string n = std::to_string((k + 1) / 2) + (k % 2 ? "A" : "B");
      keys += "\n" + n;
      sel = n == track.track.key ? k : sel;
    }
    lv_obj_t* dd = lv_dropdown_create(r);
    lv_dropdown_set_options(dd, keys.c_str());
    lv_dropdown_set_selected(dd, sel);
    lv_obj_set_width(dd, 90);
    lv_obj_add_event_cb(dd, keyPicked, LV_EVENT_VALUE_CHANGED, 0);
    lv_obj_t* b = button(r, LV_SYMBOL_SAVE " Save", saveTapped);
    lv_obj_add_state(b, LV_STATE_CHECKED);
  }
  if (track.wav) {
    lv_obj_t* r = box(body, LV_FLEX_FLOW_ROW);
    button(r, track.ready ? LV_SYMBOL_REFRESH "  Find them again" : LV_SYMBOL_REFRESH "  Make it ready", againTapped);
  }
  progressBox(body);
  wrapped(body,
          "The grid's beats are counted from the first beat, every 4th brighter on MDJ: -1 and +1 move it a beat. It's "
          "found for tracks at one steady tempo.",
          t.dim);
  showProgress();
  tick = showProgress;
  jobDone = trackDone;
}

// ------------------------------------------------------------------------------------- MDJ mode ---
static void stickTapped(lv_event_t*) {
  if (jobs::running) {
    toast("Busy: try again in a moment.", true);
    return;
  }
  hal::stickModeSet(true);  // (the board restarts into it)
  go(deckPage);
}

static void modePage(lv_obj_t* page) {
  const Theme& t = theme();
  header(page, "MDJ mode", mdjPage);
  lv_obj_t* body = scroller(page);
  lv_obj_set_style_pad_row(body, 6, 0);
  wrapped(body,
          "fm1buddy restarts as MDJ's USB stick (this SD card) and its Bluetooth DJ controller, both at once. Plug its "
          "USB-C port into the FM-1's.",
          t.text);
  lv_obj_t* row = box(body, LV_FLEX_FLOW_ROW);
  lv_obj_t* b = button(row, LV_SYMBOL_PLAY " Start", stickTapped);
  lv_obj_set_style_pad_column(row, 6, 0);
  button(row, "Controller only", to, (void*)deckPage);
  lv_obj_add_state(b, LV_STATE_CHECKED);
  if (!hal::sd()) {
    lv_obj_add_state(b, LV_STATE_DISABLED);
  }
  wrapped(body,
          "The FM-1 gives its USB port no power: run fm1buddy from its battery, or use a powered OTG Y-cable. The card has "
          "to be FAT32. The hub is off meanwhile. "
          "Controller only: MDJ plays from a stick of its own.",
          t.dim);
}
