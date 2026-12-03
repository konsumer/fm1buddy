// 2 TURN: the tracks on the SD card, onto its decks (deck.h)
#include <stdio.h>

#include "deck.h"
#include "ui_priv.h"

using namespace ui;

static std::vector<deck::Track> list;
static lv_obj_t* said;
static bool wasBusy;
static uint32_t wasThere;

static void picked(lv_event_t* e) {
  if (!deck::load(0, list[(intptr_t)lv_event_get_user_data(e)].file)) {
    toast("Busy: try again in a moment.", true);
  }
}

static void streamTick() {
  if (deck::busy != wasBusy || hal::streamThere() != wasThere) {
    go(streamPage);
    return;
  }
  if (deck::busy) {
    char b[48];
    snprintf(b, sizeof b, "Making it ready: %u%%", (unsigned)(deck::total ? deck::done * 100 / deck::total : 0));
    lv_label_set_text(said, b);
  }
}

void ui::streamPage(lv_obj_t* page) {
  const Theme& t = theme();
  wasBusy = deck::busy, wasThere = hal::streamThere();
  if (!wasBusy) {
    list = deck::tracks();  // (not while one is being made: the SD card is busy)
  }
  header(page, "2 TURN", soundsPage);
  lv_obj_t* body = scroller(page);
  lv_obj_set_style_pad_row(body, 6, 0);
  std::string on = deck::on(0), why = deck::said();
  said = label(body,
               wasBusy        ? "Making it ready..."
               : !why.empty() ? why.c_str()
               : !wasThere    ? "No 2 TURN on the hub."
               : on.empty()   ? "Tap a track: it goes on the deck."
                              : ("On the deck: " + on).c_str(),
               &lv_font_montserrat_14, why.empty() ? t.accent : t.knob[0]);
  for (size_t i = 0; i < list.size(); i++) {
    button(body, list[i].file.c_str(), picked, (void*)(intptr_t)i);
  }
  if (list.empty()) {
    label(body, "No .wav files in " TRACKS_DIR " on the SD card.", &lv_font_montserrat_14, t.dim);
  }
  tick = streamTick;
}
