// SHRUB (from the Manager page, with an FM-1 running it): its presets (tap one to play it), all of them as a bank file
// and those back onto it, and sounds as .shrub files: the one it plays saved, one loaded, and kept in a slot (shrub.h)
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "catalog.h"
#include "hal.h"
#include "jobs.h"
#include "midi.h"
#include "shrub.h"
#include "ui_priv.h"

using namespace ui;

#define PER_PAGE 16  // presets shown at once (as its editor's rows)

static void presetsPage(lv_obj_t* page);
static void bankPage(lv_obj_t* page);
static void soundPage(lv_obj_t* page);

static std::string chosen;  // the file shown
static Builder shown;       // the page showing (to show again)
static int first;           // the first preset shown
static bool keeping;        // the presets are shown to pick a slot for the sound it plays
static int asked = -1;      // the slot tapped once, to keep it in
static uint32_t listed;     // the mount jobs::presets is about (0: none)
static std::string played;  // the file whose sound it plays, and the mount that is about
static uint32_t playedOn;
static lv_obj_t* list;  // what scrolls on the presets' page
static lv_obj_t *status, *bar;

static bool ours() {
  int k = jobs::kind;
  return k >= jobs::SHRUB_LIST && k <= jobs::SHRUB_KEEP;
}

static lv_obj_t* wrapped(lv_obj_t* body, const char* text, uint32_t c) {
  lv_obj_t* l = label(body, text, &lv_font_montserrat_12, c);
  lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(l, LV_PCT(100));
  return l;
}

// a second tap does it: the first asks "Sure?"
static bool sure(lv_event_t* e, const char* ask) {
  lv_obj_t* l = lv_obj_get_child((lv_obj_t*)lv_event_get_target(e), 0);
  if (strcmp(lv_label_get_text(l), ask)) {
    lv_label_set_text(l, ask);
    return false;
  }
  return true;
}

static void progressBox(lv_obj_t* body) {
  status = label(body, "", &lv_font_montserrat_12, theme().accent);
  bar = lv_bar_create(body);
  lv_obj_set_size(bar, LV_PCT(100), 8);
  lv_bar_set_range(bar, 0, 100);
}

static void showProgress() {
  if (!status) {
    return;
  }
  bool on = jobs::running && ours();
  uint32_t t = jobs::total, d = jobs::done;
  lv_obj_update_flag(status, LV_OBJ_FLAG_HIDDEN, !on);
  lv_obj_update_flag(bar, LV_OBJ_FLAG_HIDDEN, !on || !t);
  if (on) {
    lv_label_set_text(status, devText(jobs::status()).c_str());
    lv_bar_set_value(bar, t ? (int32_t)((uint64_t)d * 100 / t) : 0, LV_ANIM_OFF);
  }
}

static void started(bool ok) {
  if (!ok) {
    toast("Busy: try again in a moment.", true);
  }
  showProgress();
}

// this device's mount: what was listed is about it, or not
static uint32_t mount() {
  midi::Dev v;
  return midi::dev(soundsDev(), v) ? v.serial : 0;
}

// the presets again, scrolled where they were
static void presetsAgain() {
  int y = list ? lv_obj_get_scroll_y(list) : 0;
  go(presetsPage);
  if (list) {
    lv_obj_update_layout(list);
    lv_obj_scroll_to_y(list, y, LV_ANIM_OFF);
  }
}

static void jobEnded() {
  int k = jobs::kind;
  if (k == jobs::PROBE) {
    soundsProbed();
    go(shown);
    return;
  }
  if (!ours()) {
    return;
  }
  std::string msg;
  bool bad = !jobs::ok;
  if (bad) {
    msg = devText(jobs::error);
    if (k == jobs::SHRUB_RESTORE && !jobs::saved.empty()) {
      msg += " (how it was is in " + jobs::saved + ")";
    }
  } else if (k == jobs::SHRUB_BACKUP || k == jobs::SHRUB_SAVE) {
    msg = "Saved as " SHRUB_DIR "/" + jobs::saved + ".";
  } else if (k == jobs::SHRUB_RESTORE) {
    msg = "Loaded. The bank it had is in " + jobs::saved + ".";
  } else if (k == jobs::SHRUB_PLAY) {
    bad = !jobs::note.empty();
    msg = bad ? devText(jobs::note) : devText("It's on the FM-1: play it.");
  } else if (k == jobs::SHRUB_KEEP) {
    bad = !jobs::note.empty();
    msg = "Kept. " + jobs::note;
  }
  if (k == jobs::SHRUB_PLAY) {
    played = jobs::ok ? chosen : "";
    playedOn = mount();
  } else if (k == jobs::SHRUB_LOAD || k == jobs::SHRUB_RESTORE) {
    played.clear();
  }
  if (k == jobs::SHRUB_LIST) {
    listed = jobs::ok ? mount() : 0;
  } else if (k == jobs::SHRUB_RESTORE || k == jobs::SHRUB_KEEP) {
    listed = 0;  // (its presets changed: listed again)
    keeping = false;
  }
  if (!msg.empty()) {
    toast(msg.c_str(), bad);
  }
  if (k == jobs::SHRUB_LOAD && shown == presetsPage) {
    presetsAgain();
    return;
  }
  go(shown);
}

// is it still there, and SHRUB? Or a message on the page
static const sounds::Speaks* device(lv_obj_t* body) {
  const sounds::Speaks* s = soundsSpeaks();
  if (!s || !s->shrub || s->proto < SHRUB_PROTOCOL) {
    wrapped(body, devText("The FM-1 isn't running SHRUB (or it went): see the Manager page.").c_str(), theme().knob[0]);
    return 0;
  }
  return s;
}

static lv_obj_t* begin(lv_obj_t* page, const char* title, Builder self, Builder back) {
  shown = self;
  status = bar = list = 0;
  header(page, title, back);
  lv_obj_t* body = scroller(page);
  lv_obj_set_style_pad_row(body, 4, 0);
  return body;
}

static void live() {
  showProgress();
  tick = showProgress;
  jobDone = jobEnded;
}

// ------------------------------------------------------------------------------------------- the page ---
static void openBank(lv_event_t* e) {
  chosen = *(std::string*)lv_event_get_user_data(e);
  go(bankPage);
}

static void openSound(lv_event_t* e) {
  chosen = *(std::string*)lv_event_get_user_data(e);
  go(soundPage);
}

static void fileList(lv_obj_t* body, std::vector<std::string>& files, lv_event_cb_t open) {
  const Theme& t = theme();
  for (std::string& f : files) {
    lv_obj_t* r = listRow(body, open, &f);
    lv_obj_t* l = line(r, f.substr(0, f.rfind('.')).c_str(), &lv_font_montserrat_16, t.text);
    lv_obj_set_flex_grow(l, 1);
    label(r, LV_SYMBOL_RIGHT, &lv_font_montserrat_14, t.dim);
  }
}

static void title(lv_obj_t* body, const char* text) {
  lv_obj_t* h = label(body, text, &lv_font_montserrat_14, theme().text);
  lv_obj_set_style_pad_top(h, 6, 0);
}

void ui::shrubPage(lv_obj_t* page) {
  const Theme& t = theme();
  lv_obj_t* body = begin(page, "SHRUB", shrubPage, soundsPage);
  const sounds::Speaks* s = device(body);
  if (!s) {
    return;
  }
  label(body, s->version, &lv_font_montserrat_14, t.text);
  lv_obj_t* b = button(body, LV_SYMBOL_LIST "  Its presets", [](lv_event_t*) {
    keeping = false;
    go(presetsPage);
  });
  lv_obj_add_state(b, LV_STATE_CHECKED);
  progressBox(body);

  title(body, "Banks: all 128 presets");
  button(body, LV_SYMBOL_SAVE "  Save its bank", [](lv_event_t*) { started(jobs::shrubBackup(soundsDev())); });
  static std::vector<std::string> banks, sounds;
  banks = shrub::banks();
  fileList(body, banks, openBank);

  title(body, "Sounds");
  button(body, LV_SYMBOL_SAVE "  Save the sound it plays", [](lv_event_t*) { started(jobs::shrubSave(soundsDev())); });
  sounds = shrub::patches();
  fileList(body, sounds, openSound);
  wrapped(body,
          hal::sd() ? "In " SHRUB_DIR
                      " on the SD card: SHRUB's own .shrubbank and .shrub files. Its web editor opens "
                      "these, and its files go here too."
                    : "No SD card.",
          t.dim);
  live();
}

// ------------------------------------------------------------------------------------------ presets ---
static void presetTapped(lv_event_t* e) {
  int k = (int)(intptr_t)lv_event_get_user_data(e);
  if (!keeping) {
    started(jobs::shrubLoad(soundsDev(), k));
  } else if (asked != k) {
    asked = k;
    presetsAgain();
  } else {
    started(jobs::shrubKeep(soundsDev(), k));
  }
}

static void turn(lv_event_t* e) {
  first = (first + (int)(intptr_t)lv_event_get_user_data(e) + SHRUB_SLOTS) % SHRUB_SLOTS;
  asked = -1;
  go(presetsPage);
}

static void presetsPage(lv_obj_t* page) {
  const Theme& t = theme();
  lv_obj_t* body = begin(page, keeping ? "Pick a slot" : "Presets", presetsPage, keeping ? soundPage : shrubPage);
  if (!device(body)) {
    return;
  }
  progressBox(body);
  if (!listed || listed != mount()) {  // asked once, and after something changed them
    if (jobs::running || !jobs::shrubList(soundsDev())) {
      wrapped(body, "Busy: try again in a moment.", t.dim);
    }
    live();
    return;
  }
  lv_obj_t* row = box(body, LV_FLEX_FLOW_ROW);
  lv_obj_set_width(row, LV_PCT(100));
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  list = body;
  button(row, LV_SYMBOL_LEFT, turn, (void*)(intptr_t)-PER_PAGE);
  char text[32];
  snprintf(text, sizeof text, "%d - %d", first + 1, first + PER_PAGE);
  label(row, text, &lv_font_montserrat_14, t.text);
  button(row, LV_SYMBOL_RIGHT, turn, (void*)(intptr_t)PER_PAGE);
  for (int k = first; k < first + PER_PAGE && k < (int)jobs::presets.size(); k++) {
    const shrub::Preset& p = jobs::presets[k];
    bool on = keeping ? k == asked : k == jobs::preset;
    lv_obj_t* r = listRow(body, presetTapped, (void*)(intptr_t)k);
    snprintf(text, sizeof text, "%03d", k + 1);
    label(r, text, &lv_font_montserrat_12, on ? t.accent : t.dim);
    std::string name = keeping && on ? "Replace " + p.name + "?" : p.name;
    lv_obj_t* l = line(r, name.c_str(), &lv_font_montserrat_16, on ? t.accent : t.text);
    lv_obj_set_flex_grow(l, 1);
    label(r, (std::string(p.user ? "yours  " : "") + shrubfmt::CATEGORIES[p.category]).c_str(), &lv_font_montserrat_12,
          p.user ? t.knob[3] : t.dim);
  }
  live();
}

// --------------------------------------------------------------------------------------------- files ---
static void deleteTapped(lv_event_t* e) {
  if (!sure(e, "Sure?")) {
    return;
  }
  if (remove(catalog::path(std::string(SHRUB_DIR "/") + chosen).c_str())) {
    toast("Can't delete it.", true);
    return;
  }
  toast("Deleted.");
  go(shrubPage);
}

static void deleteButton(lv_obj_t* body) {
  lv_obj_t* d = button(body, LV_SYMBOL_TRASH "  Delete the file", deleteTapped);
  lv_obj_set_style_margin_top(d, 6, 0);
}

static void bankPage(lv_obj_t* page) {
  const Theme& t = theme();
  lv_obj_t* body = begin(page, chosen.c_str(), bankPage, shrubPage);
  std::string what;
  bool good;
  {
    shrub::Bank b;  // (big: gone before the job reads it again)
    good = shrub::readBank(chosen, b, what);
    if (good) {
      what = shrub::summary(b);
    }
  }
  wrapped(body, what.c_str(), good ? t.text : t.knob[0]);
  if (good && device(body)) {
    lv_obj_t* r = button(body, LV_SYMBOL_UPLOAD "  Load it", [](lv_event_t* e) {
      if (sure(e, "Sure? It replaces all 128")) {
        started(jobs::shrubRestore(soundsDev(), chosen));
      }
    });
    lv_obj_add_state(r, LV_STATE_CHECKED);
    progressBox(body);
    wrapped(body,
            devText("All the FM-1's presets and wavetables are replaced by it (its MIDI map and drums too, if it has "
                    "them). What the FM-1 has is saved first, to go back to.")
                .c_str(),
            t.dim);
  }
  deleteButton(body);
  live();
}

static void soundPage(lv_obj_t* page) {
  const Theme& t = theme();
  lv_obj_t* body = begin(page, chosen.c_str(), soundPage, shrubPage);
  shrub::Patch p;
  std::string why;
  if (!shrub::readPatch(chosen, p, why)) {
    wrapped(body, why.c_str(), t.knob[0]);
    deleteButton(body);
    live();
    return;
  }
  label(body, p.name.c_str(), &lv_font_montserrat_16, t.text);
  wrapped(body, shrub::summary(p).c_str(), t.dim);
  if (const sounds::Speaks* s = device(body)) {
    const char* has = strchr(s->version, ' ');  // ("SHRUB 2.18")
    if (has && !p.version.empty() && shrubfmt::older(has + 1, p.version)) {
      wrapped(body, devText("It's from SHRUB " + p.version + ", newer than the FM-1's: update that if it sounds wrong.").c_str(),
              t.knob[1]);
    }
    lv_obj_t* r = button(body, LV_SYMBOL_PLAY "  Load it to play", [](lv_event_t*) { started(jobs::shrubPlay(soundsDev(), chosen)); });
    lv_obj_add_state(r, LV_STATE_CHECKED);
    progressBox(body);
    wrapped(body,
            devText("The sound the FM-1 plays is replaced, not its presets. Sequences or drums this file doesn't have "
                    "stay as they are.")
                .c_str(),
            t.dim);
    if (played == chosen && playedOn == mount()) {  // (else it's another sound that would be kept)
      button(body, LV_SYMBOL_SAVE "  Keep it in a slot", [](lv_event_t*) {
        keeping = true;
        asked = -1;
        go(presetsPage);
      });
    }
  }
  deleteButton(body);
  live();
}
