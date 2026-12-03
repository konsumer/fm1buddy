// 2 TURN's stream, tested (hal.h streamTest): how fast it takes what's sent
#include <stdio.h>

#include "ui_priv.h"

using namespace ui;

static lv_obj_t* said;
static bool wasOn, wasThere;

static void toggled(lv_event_t*) {
  hal::StreamStats s;
  hal::streamStats(s);
  hal::streamTest(!s.on);
}

static void streamTick() {
  hal::StreamStats s;
  hal::streamStats(s);
  if (s.on != wasOn || s.there != wasThere) {
    go(streamPage);
    return;
  }
  char b[120];
  snprintf(b, sizeof b, "%u KB/s\n%u MB in %u s\nlongest 4 KB: %u ms\nerrors: %u",
           (unsigned)(s.ms ? (uint64_t)s.bytes * 1000 / 1024 / s.ms : 0), (unsigned)(s.bytes >> 20), (unsigned)(s.ms / 1000),
           (unsigned)s.worst, (unsigned)s.errors);
  lv_label_set_text(said, b);
}

void ui::streamPage(lv_obj_t* page) {
  const Theme& t = theme();
  hal::StreamStats s;
  hal::streamStats(s);
  wasOn = s.on, wasThere = s.there;
  header(page, "2 TURN", soundsPage);
  lv_obj_t* body = scroller(page);
  lv_obj_set_style_pad_row(body, 8, 0);
  if (!s.there) {
    label(body, "No 2 TURN on the hub (or not one with the stream).", &lv_font_montserrat_14, t.dim);
  } else {
    button(body, s.on ? LV_SYMBOL_STOP " Stop" : LV_SYMBOL_PLAY " Stream test", toggled);
  }
  said = label(body, "", &lv_font_montserrat_20, t.accent);
  tick = streamTick;
}
