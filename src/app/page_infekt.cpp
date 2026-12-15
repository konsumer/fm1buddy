// InfeKt (from the Manager page, with an FM-1 running it): the names in its banks, all of them backed up to a file and
// a backup back, and files of Virus or InfeKt patches: one to play, or all of them into a bank (infekt.h)
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "catalog.h"
#include "hal.h"
#include "infekt.h"
#include "jobs.h"
#include "midi.h"
#include "ui_priv.h"

using namespace ui;

#define PER_PAGE 16  // names or patches shown at once

static void banksPage(lv_obj_t* page);
static void filePage(lv_obj_t* page);

static std::string chosen;  // the file shown
static Builder shown;       // the page showing (to show again)
static int bank;            // the bank shown, or to load into
static int first;           // the first slot or patch shown
static int playing = -1;    // the file's patch it plays (chosen's)
static uint32_t listed;     // the mount jobs::bankNames is about (0: none)
static lv_obj_t *status, *bar;

static bool ours() {
  int k = jobs::kind;
  return k >= jobs::INFEKT_NAMES && k <= jobs::INFEKT_SAVE;
}

static lv_obj_t* wrapped(lv_obj_t* body, const char* text, uint32_t c) {
  lv_obj_t* l = label(body, text, &lv_font_montserrat_12, c);
  lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(l, LV_PCT(100));
  return l;
}

// a second tap does it: the first asks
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

// this device's mount: what was read is about it, or not
static uint32_t mount() {
  midi::Dev v;
  return midi::dev(soundsDev(), v) ? v.serial : 0;
}

static std::string firstSaved() {
  return jobs::saved.empty() ? "" : " What it had is in " + jobs::saved + ".";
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
    if ((k == jobs::INFEKT_RESTORE || k == jobs::INFEKT_LOAD) && !jobs::saved.empty()) {
      msg += " (how it was is in " + jobs::saved + ")";
    }
  } else if (k == jobs::INFEKT_BACKUP) {
    msg = jobs::saved.empty() ? "The banks are empty: nothing to save." : "Saved as " INFEKT_DIR "/" + jobs::saved + ".";
  } else if (k == jobs::INFEKT_SAVE) {
    msg = "Saved as " INFEKT_DIR "/" + jobs::saved + ".";
  } else if (k == jobs::INFEKT_RESTORE || k == jobs::INFEKT_LOAD) {
    msg = "Loaded." + firstSaved() + (jobs::note.empty() ? "" : " " + devText(jobs::note));
  } else if (k == jobs::INFEKT_PLAY) {
    msg = devText("It's on the FM-1: play it. The FM-1's SAVE keeps it.");
  }
  if (k == jobs::INFEKT_NAMES) {
    listed = jobs::ok ? mount() : 0;
  } else if (k == jobs::INFEKT_RESTORE || k == jobs::INFEKT_LOAD) {
    listed = 0;
  }
  if (k == jobs::INFEKT_PLAY && bad) {
    playing = -1;
  }
  if (!msg.empty()) {
    toast(msg.c_str(), bad);
  }
  go(shown);
}

// is it still there, and InfeKt? Or a message on the page
static const sounds::Speaks* device(lv_obj_t* body) {
  const sounds::Speaks* s = soundsSpeaks();
  if (!s || !s->infekt || s->proto < INFEKT_PROTOCOL) {
    wrapped(body, devText("The FM-1 isn't running InfeKt (or it went): see the Manager page.").c_str(), theme().knob[0]);
    return 0;
  }
  return s;
}

static lv_obj_t* begin(lv_obj_t* page, const char* title, Builder self, Builder back) {
  shown = self;
  status = bar = 0;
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

// < text >: each arrow turns by step
static void stepper(lv_obj_t* body, const char* text, lv_event_cb_t turn, int step) {
  lv_obj_t* row = box(body, LV_FLEX_FLOW_ROW);
  lv_obj_set_width(row, LV_PCT(100));
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  button(row, LV_SYMBOL_LEFT, turn, (void*)(intptr_t)-step);
  label(row, text, &lv_font_montserrat_14, theme().text);
  button(row, LV_SYMBOL_RIGHT, turn, (void*)(intptr_t)step);
}

static int by(lv_event_t* e) {
  return (int)(intptr_t)lv_event_get_user_data(e);
}

// ------------------------------------------------------------------------------------------- the page ---
static void openFile(lv_event_t* e) {
  chosen = *(std::string*)lv_event_get_user_data(e);
  first = 0;
  playing = -1;
  go(filePage);
}

static void title(lv_obj_t* body, const char* text) {
  lv_obj_t* h = label(body, text, &lv_font_montserrat_14, theme().text);
  lv_obj_set_style_pad_top(h, 6, 0);
}

void ui::infektPage(lv_obj_t* page) {
  const Theme& t = theme();
  lv_obj_t* body = begin(page, "InfeKt", infektPage, soundsPage);
  const sounds::Speaks* s = device(body);
  if (!s) {
    return;
  }
  label(body, s->version, &lv_font_montserrat_14, t.text);
  lv_obj_t* b = button(body, (LV_SYMBOL_LIST "  " + devText("Banks on the FM-1")).c_str(), [](lv_event_t*) {
    first = 0;
    go(banksPage);
  });
  lv_obj_add_state(b, LV_STATE_CHECKED);
  progressBox(body);

  title(body, "Backups and patches (" INFEKT_DIR ")");
  button(body, LV_SYMBOL_SAVE "  Save backup to SD", [](lv_event_t*) { started(jobs::infektBackup(soundsDev())); });
  button(body, LV_SYMBOL_SAVE "  Save current patch to SD", [](lv_event_t*) { started(jobs::infektSave(soundsDev())); });
  static std::vector<std::string> files;
  files = infekt::files();
  for (std::string& f : files) {
    lv_obj_t* r = listRow(body, openFile, &f);
    lv_obj_t* l = line(r, f.substr(0, f.rfind('.')).c_str(), &lv_font_montserrat_16, t.text);
    lv_obj_set_flex_grow(l, 1);
    label(r, LV_SYMBOL_RIGHT, &lv_font_montserrat_14, t.dim);
  }
  wrapped(body,
          hal::sd() ? ".syx and .mid files of InfeKt or Virus patches. InfeKt's web page opens the backups saved "
                      "here, and its files go here too."
                    : "No SD card.",
          t.dim);
  live();
}

// -------------------------------------------------------------------------------------------- banks ---
// the device's banks (from its hello: the SMK-37 Elite has A-D, B its factory bank)
static infekt::Layout layout() {
  infekt::Layout L;
  if (const sounds::Speaks* s = soundsSpeaks()) {
    L.banks = s->infektBanks ? s->infektBanks : INFEKT_BANKS;
    L.readOnly = s->infektReadOnly;
  }
  return L;
}

// the next bank that way (only those it can write, to load into one)
static void stepBank(int way, bool writable) {
  infekt::Layout L = layout();
  for (int k = 0; k < L.banks; k++) {
    bank = (bank + way + L.banks) % L.banks;
    if (!writable || L.writable(bank)) {
      return;
    }
  }
}

static void turnBank(lv_event_t* e) {
  stepBank(by(e) > 0 ? 1 : -1, shown == filePage);
  first = 0;
  go(shown);
}

static void turnPage(lv_event_t* e) {
  first = (first + by(e) + INFEKT_SLOTS) % INFEKT_SLOTS;
  go(shown);
}

static void banksPage(lv_obj_t* page) {
  const Theme& t = theme();
  lv_obj_t* body = begin(page, devText("Banks on the FM-1").c_str(), banksPage, infektPage);
  if (!device(body)) {
    return;
  }
  char text[32];
  infekt::Layout L = layout();
  if (bank >= L.banks) {
    bank = 0;
  }
  snprintf(text, sizeof text, bank == L.readOnly ? "Bank %c (factory)" : "Bank %c", infektfmt::letter(bank));
  stepper(body, text, turnBank, 1);
  progressBox(body);
  if (!listed || listed != mount() || jobs::bankOf != bank) {
    if (!(jobs::running && jobs::kind == jobs::INFEKT_NAMES) && !jobs::infektNames(soundsDev(), bank)) {
      wrapped(body, "Busy: try again in a moment.", t.dim);
    }
    live();
    return;
  }
  snprintf(text, sizeof text, "%03d - %03d", first + 1, first + PER_PAGE);
  stepper(body, text, turnPage, PER_PAGE);
  for (int k = first; k < first + PER_PAGE && k < (int)jobs::bankNames.size(); k++) {
    const std::string& n = jobs::bankNames[k];
    lv_obj_t* r = box(body, LV_FLEX_FLOW_ROW);
    lv_obj_set_width(r, LV_PCT(100));
    lv_obj_set_style_pad_column(r, 8, 0);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t* at = label(r, infektfmt::slotName(bank, k).c_str(), &lv_font_montserrat_12, t.dim);
    lv_obj_set_width(at, 40);
    line(r, n.empty() ? "-" : n.c_str(), &lv_font_montserrat_16, n.empty() ? t.dim : t.text);
  }
  wrapped(body, devText("Play them from the FM-1. To load a file's patches into a bank, tap the file.").c_str(), t.dim);
  live();
}

// --------------------------------------------------------------------------------------------- files ---
static void deleteTapped(lv_event_t* e) {
  if (!sure(e, "Sure?")) {
    return;
  }
  if (remove(catalog::path(std::string(INFEKT_DIR "/") + chosen).c_str())) {
    toast("Can't delete it.", true);
    return;
  }
  toast("Deleted.");
  go(infektPage);
}

static void patchTapped(lv_event_t* e) {
  int k = by(e);
  if (jobs::infektPlay(soundsDev(), chosen, k)) {
    playing = k;
    showProgress();
  } else {
    started(false);
  }
}

static void turnPatches(lv_event_t* e) {
  first = std::max(0, first + by(e));
  go(filePage);
}

static void filePage(lv_obj_t* page) {
  const Theme& t = theme();
  lv_obj_t* body = begin(page, chosen.c_str(), filePage, infektPage);
  infektfmt::File f;
  std::string why;
  if (!infekt::read(chosen, f, why)) {
    wrapped(body, why.c_str(), t.knob[0]);
  } else {
    wrapped(body, infekt::summary(f).c_str(), t.text);
    std::vector<const infektfmt::Patch*> banks[INFEKT_BANKS];
    bool isBackup = infektfmt::backup(f, banks, why);
    if (device(body)) {
      if (isBackup) {
        lv_obj_t* r = button(body, (LV_SYMBOL_UPLOAD "  " + devText("Restore to FM-1")).c_str(), [](lv_event_t* e) {
          if (sure(e, "Sure? It replaces those slots")) {
            started(jobs::infektRestore(soundsDev(), chosen));
          }
        });
        lv_obj_add_state(r, LV_STATE_CHECKED);
        progressBox(body);
        std::string note =
            "Each patch goes back into its slot: the FM-1's other slots stay as they are. What the FM-1 has is saved "
            "first, to go back to.";
        std::string out;
        infekt::Layout L = layout();
        for (int k = 0; k < INFEKT_BANKS; k++) {
          if (!banks[k].empty() && !L.writable(k)) {
            out += std::string(out.empty() ? "" : ", ") + infektfmt::letter(k);
          }
        }
        if (!out.empty()) {
          note += " Bank" + std::string(out.size() > 1 ? "s " : " ") + out + " left out: the FM-1 can't write " +
                  (out.size() > 1 ? "them." : "it.");
        }
        wrapped(body, devText(note).c_str(), out.empty() ? t.dim : t.knob[1]);
      } else {
        char text[48];
        if (!layout().writable(bank)) {
          stepBank(1, true);
        }
        snprintf(text, sizeof text, "Into bank %c", infektfmt::letter(bank));
        stepper(body, text, turnBank, 1);
        std::vector<int> where = infekt::slots(f);
        int lo = INFEKT_SLOTS, hi = -1, n = 0;
        for (int w : where) {
          if (w >= 0) {
            lo = std::min(lo, w), hi = std::max(hi, w), n++;
          }
        }
        static char ask[64];
        snprintf(ask, sizeof ask, "Sure? It replaces %s-%s", infektfmt::slotName(bank, lo).c_str(),
                 infektfmt::slotName(bank, hi).c_str());
        snprintf(text, sizeof text, LV_SYMBOL_UPLOAD "  Load to bank %c", infektfmt::letter(bank));
        lv_obj_t* r = button(body, text, [](lv_event_t* e) {
          if (sure(e, ask)) {
            started(jobs::infektLoad(soundsDev(), chosen, bank));
          }
        });
        lv_obj_add_state(r, LV_STATE_CHECKED);
        progressBox(body);
        std::string note = "Patches go into " + infektfmt::slotName(bank, lo) + "-" + infektfmt::slotName(bank, hi);
        if (n < (int)f.patches.size()) {
          note += " (" + std::to_string(f.patches.size() - n) + " don't fit)";
        }
        note += ". What the FM-1 has is saved first, to go back to.";
        wrapped(body, devText(note).c_str(), t.dim);
      }

      title(body, "Patches: tap one to play it now");
      int n = (int)f.patches.size();
      if (first >= n) {
        first = 0;
      }
      if (n > PER_PAGE) {
        char text[32];
        snprintf(text, sizeof text, "%d - %d of %d", first + 1, std::min(first + PER_PAGE, n), n);
        stepper(body, text, turnPatches, PER_PAGE);
      }
      for (int k = first; k < first + PER_PAGE && k < n; k++) {
        const infektfmt::Patch& p = f.patches[k];
        bool on = k == playing;
        lv_obj_t* r = listRow(body, patchTapped, (void*)(intptr_t)k);
        lv_obj_t* l = line(r, p.name.empty() ? "(no name)" : p.name.c_str(), &lv_font_montserrat_16, on ? t.accent : t.text);
        lv_obj_set_flex_grow(l, 1);
        if (isBackup) {
          label(r, infektfmt::slotName(p.bank - 3, p.prog).c_str(), &lv_font_montserrat_12, t.dim);
        }
        if (on) {
          label(r, LV_SYMBOL_PLAY, &lv_font_montserrat_14, t.accent);
        }
      }
    }
  }
  lv_obj_t* d = button(body, LV_SYMBOL_TRASH "  Delete the file", deleteTapped);
  lv_obj_set_style_margin_top(d, 6, 0);
  live();
}
