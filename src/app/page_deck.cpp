// The DJ controller (from MDJ's page, and all there is in USB stick mode): the touchscreen as a Hercules DJControl Mix
// Ultra, which MDJ knows (MDJ is the Bluetooth central: it finds "fm1buddy" on its settings page, row BT). What each
// control sends is MDJ 0.37's own table (its buttons and jog wheels, volumes, filters), and the Mix Ultra's bytes
// for the rest. Anything MDJ plays is heard by it alone: it isn't sent to the hub's devices
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "hal.h"
#include "midi.h"
#include "ui_priv.h"

using namespace ui;

#define BAR_H 30
#define FINGERS 2
#define POLL_MS 10
#define JOG_PX 4  // a jog step, in pixels
#define BROWSE_PX 14
#define TEMPO_MID 8192

struct DeckSetup {
  uint8_t version;
  uint8_t chans;  // 0: the buttons on channels 1 and 2 (MDJ 0.37's table), 1: on 2 and 3 (the Mix Ultra's own)
  uint8_t jog;    // the jog wheel's CC: 9 (its ring), 10 (its top)
};
static DeckSetup cfg;
static bool loaded;
static uint8_t tab;
static bool store;  // the cue points' pads store, instead of jump

static void load() {
  if (!loaded) {
    loaded = true;
    if (!hal::load("deck", &cfg, sizeof cfg) || cfg.version != 1) {
      cfg = {1, 0, 9};
    }
  }
}

enum Kind { BUTTON,   // a note while it's held
            FADER,    // a CC, dragged up and down
            JOG,      // relative steps, dragged along
            TEMPO,    // a 14-bit CC, dragged along
            BROWSE,   // relative steps, dragged up and down
            STORE };  // ours: the pads store

struct Control {
  Kind kind;
  uint8_t deck, status, num;
  bool center;  // two taps put it in the middle
  int x, y, w, h;
  lv_obj_t *obj, *fill;
};
static std::vector<Control> controls;

// what the faders are at, kept while the pages change (the last of it MDJ was told)
static int values[2][5] = {{100, 64, 64, 64, 64}, {100, 64, 64, 64, 64}};  // volume, filter, low, mid, high (CC 0-4)
static int tempos[2] = {TEMPO_MID, TEMPO_MID};

static struct Track {
  bool on;
  uint8_t id;
  int c;       // the control it's on
  int x, y;    // where the last step was
  float from;  // the fader's value as it began
  int x0, y0;
  uint8_t note;  // a button's: what it sent
} tracks[FINGERS];

static lv_obj_t *surface, *dot;
static lv_timer_t* poller;
static uint32_t shownSeq;

// --------------------------------------------------------------------------------------- sending ---
static bool connected() {
  midi::Dev v;
  for (int d = MIDI_USB; d < MIDI_TOUCH; d++) {
    if (midi::dev(d, v) && !strcmp(v.base, "bluetooth host")) {
      return true;
    }
  }
  return false;
}

static void out(uint8_t a, uint8_t b, uint8_t c) {
  uint8_t m[3] = {a, b, c};
  midi::Dev v;
  for (int d = MIDI_USB; d < MIDI_TOUCH; d++) {
    if (midi::dev(d, v) && !strcmp(v.base, "bluetooth host")) {
      midi::send(d, m, 3);
    }
  }
}

static int& value(const Control& c) {
  return values[c.deck][c.num];
}

static void showFader(Control& c) {
  if (c.kind == FADER) {
    int h = value(c) * (c.h - 4) / 127;
    lv_obj_set_size(c.fill, c.w - 4, h < 2 ? 2 : h);
    lv_obj_align(c.fill, LV_ALIGN_BOTTOM_MID, 0, 0);
  } else if (c.kind == TEMPO) {
    lv_obj_set_size(c.fill, 6, c.h - 4);
    lv_obj_align(c.fill, LV_ALIGN_LEFT_MID, tempos[c.deck] * (c.w - 10) / 16383, 0);
  }
}

static void setValue(Control& c, int v) {
  if (c.kind == FADER) {
    v = v < 0 ? 0 : v > 127 ? 127
                            : v;
    if (v == value(c)) {
      return;
    }
    value(c) = v;
    out(c.status, c.num, (uint8_t)v);
  } else {
    v = v < 0 ? 0 : v > 16383 ? 16383
                              : v;
    if (v == tempos[c.deck]) {
      return;
    }
    tempos[c.deck] = v;
    out(c.status, c.num, (uint8_t)(v >> 7));
    out(c.status, c.num + 32, (uint8_t)(v & 127));
  }
  showFader(c);
}

static void lit(Control& c, bool on) {
  if (c.obj) {
    const Theme& t = theme();
    lv_obj_set_style_bg_color(c.obj, color(on ? t.accent : t.off), 0);
  }
}

// ----------------------------------------------------------------------------------------- fingers ---
static void start(Track& tr, const hal::Finger& f) {
  int x = f.x, y = f.y - BAR_H;
  for (size_t i = 0; i < controls.size(); i++) {
    Control& c = controls[i];
    if (x < c.x || y < c.y || x >= c.x + c.w || y >= c.y + c.h) {
      continue;
    }
    for (auto& o : tracks) {
      if (o.on && o.c == (int)i) {
        return;  // (another finger has it)
      }
    }
    tr = {true, f.id, (int)i, x, y, 0, x, y, 0};
    switch (c.kind) {
      case BUTTON:
        tr.note = (uint8_t)(c.num + (store && (c.status & 0xF) >= 6 ? 8 : 0));  // (the pads: shifted, 8 up)
        out(c.status, tr.note, 127);
        lit(c, true);
        break;
      case STORE:
        store = !store;
        lit(c, store);
        break;
      case FADER:
        tr.from = (float)value(c);
        break;
      case TEMPO:
        tr.from = (float)tempos[c.deck];
        break;
      default:
        lit(c, true);
    }
    if (c.center) {
      static int last = -1;
      static uint32_t lastAt;
      if (last == (int)i && lv_tick_elaps(lastAt) < 350) {
        setValue(c, c.kind == TEMPO ? TEMPO_MID : 64);
        tr.from = c.kind == TEMPO ? TEMPO_MID : 64;
      }
      last = (int)i;
      lastAt = lv_tick_get();
    }
    return;
  }
}

static void move(Track& tr, const hal::Finger& f) {
  Control& c = controls[tr.c];
  int x = f.x, y = f.y - BAR_H;
  if (c.kind == FADER) {
    if (abs(y - tr.y0) > 4) {  // (a tap moves nothing)
      setValue(c, (int)(tr.from + (tr.y0 - y) * 127.0f / c.h));
    }
  } else if (c.kind == TEMPO) {
    if (abs(x - tr.x0) > 4) {
      setValue(c, (int)(tr.from + (x - tr.x0) * 16383.0f / c.w));
    }
  } else if (c.kind == JOG || c.kind == BROWSE) {
    int px = c.kind == JOG ? JOG_PX : BROWSE_PX;
    int& at = c.kind == JOG ? tr.x : tr.y;
    int steps = ((c.kind == JOG ? x : y) - at) / px;
    for (int i = 0; i < abs(steps) && i < 8; i++) {
      out(c.status, c.num, steps > 0 ? 0x01 : 0x7F);
    }
    at += steps * px;
  }
}

static void end(Track& tr) {
  Control& c = controls[tr.c];
  if (c.kind == BUTTON) {
    out(c.status, tr.note, 0);
  }
  if (c.kind != STORE) {
    lit(c, false);
  }
  tr.on = false;
}

static void poll(lv_timer_t*) {
  hal::Finger f[FINGERS];
  int n = hal::fingers(f, FINGERS);
  bool used[FINGERS] = {};
  for (auto& tr : tracks) {
    if (!tr.on) {
      continue;
    }
    int k = 0;
    while (k < n && f[k].id != tr.id) {
      k++;
    }
    if (k == n) {
      end(tr);
    } else {
      used[k] = true;
      move(tr, f[k]);
    }
  }
  // nothing new starts with a finger that was down before (on the bar, or the page before)
  static int was;
  for (int k = 0; k < n && n > was; k++) {
    if (used[k] || f[k].y < BAR_H) {
      continue;
    }
    for (auto& tr : tracks) {
      if (!tr.on) {
        start(tr, f[k]);
        break;
      }
    }
  }
  was = n;
  if (shownSeq != midi::seq) {
    shownSeq = midi::seq;
    lv_obj_set_style_text_color(dot, color(connected() ? theme().accent : theme().off), 0);
  }
}

static void gone(lv_event_t*) {
  for (auto& tr : tracks) {  // (a finger still down as the page goes: its note mustn't hang)
    if (tr.on) {
      end(tr);
    }
  }
  if (poller) {
    lv_timer_delete(poller);
    poller = 0;
  }
  controls.clear();
  surface = dot = 0;
}

// ------------------------------------------------------------------------------------------ the page ---
static void setupPage_(lv_obj_t* page);

static Control& add(Kind k, int deck, uint8_t st, uint8_t num, const char* name, int x, int y, int w, int h, bool center = false) {
  const Theme& t = theme();
  Control c = {k, (uint8_t)deck, st, num, center, x, y, w, h, 0, 0};
  c.obj = lv_obj_create(surface);
  lv_obj_remove_style_all(c.obj);
  lv_obj_set_pos(c.obj, x + 1, y + 1);
  lv_obj_set_size(c.obj, w - 2, h - 2);
  lv_obj_set_style_radius(c.obj, 5, 0);
  lv_obj_set_style_bg_color(c.obj, color(t.off), 0);
  lv_obj_set_style_bg_opa(c.obj, LV_OPA_COVER, 0);
  lv_obj_remove_flag(c.obj, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
  if (k == FADER || k == TEMPO) {
    c.fill = lv_obj_create(c.obj);
    lv_obj_remove_style_all(c.fill);
    lv_obj_set_style_radius(c.fill, 4, 0);
    lv_obj_set_style_bg_color(c.fill, color(t.knob[deck ? 2 : 0]), 0);
    lv_obj_set_style_bg_opa(c.fill, LV_OPA_70, 0);
  }
  lv_obj_t* l = label(c.obj, name, &lv_font_montserrat_12, t.text);
  lv_obj_center(l);
  controls.push_back(c);
  showFader(controls.back());
  return controls.back();
}

static void mixTab(int H) {
  static const char* NAMES[] = {"VOL", "FLT", "LOW", "MID", "HI"};
  static const uint8_t ORDER[] = {4, 3, 2, 1, 0};
  int w = SCREEN_W / 2, top = H * 22 / 100, jog = H * 22 / 100;
  for (int d = 0; d < 2; d++) {
    int x = d * w;
    uint8_t note = (uint8_t)(0x90 + d + cfg.chans), cc = (uint8_t)(0xB1 + d);
    int b = (w - 2) / 3;
    add(BUTTON, d, note, 7, d ? "PLAY B" : "PLAY A", x + 1, 0, b, top);
    add(BUTTON, d, note, 6, "CUE", x + 1 + b, 0, b, top);
    add(BUTTON, d, note, 5, "SYNC", x + 1 + 2 * b, 0, b, top);
    int fw = (w - 2) / 5;
    for (int i = 0; i < 5; i++) {
      int k = ORDER[d ? 4 - i : i];  // (the volumes in the middle of the screen, next to each other)
      add(FADER, d, cc, (uint8_t)k, NAMES[k], x + 1 + i * fw, top, fw, H - top - jog, k != 0);
    }
    add(JOG, d, cc, cfg.jog, d ? "JOG B" : "JOG A", x + 1, H - jog, w - 2, jog);
  }
}

static void padsTab(int H) {
  int w = SCREEN_W / 2, mid = H * 20 / 100, ph = (H - 2 * mid) / 2;
  for (int d = 0; d < 2; d++) {
    int x = d * w, pw = (w - 4) / 4;
    for (int i = 0; i < 8; i++) {
      char s[4];
      snprintf(s, sizeof s, "%c%d", d ? 'B' : 'A', i + 1);
      add(BUTTON, d, (uint8_t)(0x96 + d), (uint8_t)i, s, x + 2 + (i % 4) * pw, (i / 4) * ph, pw, ph);
    }
    add(TEMPO, d, (uint8_t)(0xB1 + d), 8, d ? "TEMPO B" : "TEMPO A", x + 2, 2 * ph, w - 4, mid, true);
  }
  Control& c = add(STORE, 0, 0, 0, "STORE: the pads keep the cue points instead", 2, 2 * ph + mid, SCREEN_W - 4, H - 2 * ph - mid);
  lit(c, store);
}

static void tracksTab(int H) {
  int w = SCREEN_W / 2, b = H * 35 / 100;
  add(BROWSE, 0, 0xB0, 1, "Drag up and down: the track list", 2, 0, SCREEN_W - 4, H - b);
  add(BUTTON, 0, 0x91, 0x0D, "LOAD A", 2, H - b, w - 3, b);
  add(BUTTON, 1, 0x92, 0x0D, "LOAD B", w + 1, H - b, w - 3, b);
}

static void pickTab(lv_event_t* e) {
  uint32_t* b = (uint32_t*)lv_event_get_param(e);
  if (b && *b != tab) {
    tab = (uint8_t)*b;
    go(deckPage);
  }
}

static void bluetoothOn(lv_event_t*) {
  hal::bleOn(true);
  bool on = true;
  hal::save("bluetooth", &on, 1);
  midi::route(true);
  go(deckPage);
}

static void backTapped(lv_event_t* e) {
  if (!hal::stickMode()) {
    go(SOUNDS, mdjPage);
    return;
  }
  lv_obj_t* l = lv_obj_get_child((lv_obj_t*)lv_event_get_target(e), 0);
  if (strcmp(lv_label_get_text(l), "Stop?")) {  // (it takes the stick out while the FM-1 may be playing from it)
    lv_label_set_text(l, "Stop?");
    lv_obj_set_width((lv_obj_t*)lv_event_get_target(e), 60);
    return;
  }
  hal::stickModeSet(false);  // (the board restarts)
  go(SOUNDS, mdjPage);
}

void ui::deckPage(lv_obj_t* page) {
  load();
  const Theme& t = theme();
  fullscreen(true);
  lv_obj_set_style_pad_all(page, 0, 0);
  lv_obj_set_style_pad_row(page, 0, 0);
  lv_obj_t* bar = box(page, LV_FLEX_FLOW_ROW);
  lv_obj_set_size(bar, SCREEN_W, BAR_H);
  lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_hor(bar, 3, 0);
  lv_obj_set_style_pad_column(bar, 4, 0);
  lv_obj_set_style_bg_color(bar, color(t.panel), 0);
  lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
  lv_obj_t* back = button(bar, hal::stickMode() ? LV_SYMBOL_STOP : LV_SYMBOL_LEFT, backTapped);
  lv_obj_set_size(back, 36, 26);
  lv_obj_set_style_pad_hor(back, 2, 0);
  static const char* tabs[] = {"Mix", "Pads", "Tracks", ""};
  lv_obj_t* m = lv_buttonmatrix_create(bar);
  lv_buttonmatrix_set_map(m, tabs);
  lv_buttonmatrix_set_button_ctrl_all(m, LV_BUTTONMATRIX_CTRL_CHECKABLE);
  lv_buttonmatrix_set_one_checked(m, true);
  lv_buttonmatrix_set_button_ctrl(m, tab % 3, LV_BUTTONMATRIX_CTRL_CHECKED);
  lv_obj_set_size(m, 160, 28);
  lv_obj_set_style_pad_all(m, 1, 0);
  lv_obj_set_style_border_width(m, 0, 0);
  lv_obj_add_event_cb(m, pickTab, LV_EVENT_VALUE_CHANGED, 0);
  lv_obj_t* gap = box(bar, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_grow(gap, 1);
  lv_obj_set_flex_align(gap, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  bool on = hal::bleIsOn() && midi::routing;
  if (!on) {
    lv_obj_t* b = button(gap, LV_SYMBOL_BLUETOOTH " Off", bluetoothOn);
    lv_obj_set_height(b, 26);
    lv_obj_set_style_pad_ver(b, 2, 0);
    lv_obj_set_style_pad_hor(b, 5, 0);
    lv_obj_set_style_text_color(b, color(t.knob[1]), 0);
  }
  dot = label(gap, on ? LV_SYMBOL_BLUETOOTH : "", &lv_font_montserrat_16, connected() ? t.accent : t.off);
  lv_obj_t* gear = button(bar, LV_SYMBOL_SETTINGS, [](lv_event_t*) { go(setupPage_); });
  lv_obj_set_size(gear, 36, 26);

  int H = SCREEN_H - BAR_H;
  surface = lv_obj_create(page);
  lv_obj_remove_style_all(surface);
  lv_obj_set_size(surface, SCREEN_W, H);
  lv_obj_remove_flag(surface, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
  lv_obj_set_style_bg_color(surface, color(t.bg), 0);
  lv_obj_set_style_bg_opa(surface, LV_OPA_COVER, 0);
  lv_obj_add_event_cb(surface, gone, LV_EVENT_DELETE, 0);
  controls.clear();
  controls.reserve(24);
  store = store && tab == 1;
  tab == 0 ? mixTab(H) : tab == 1 ? padsTab(H)
                                  : tracksTab(H);
  for (auto& tr : tracks) {
    tr.on = false;
  }
  shownSeq = midi::seq;
  if (poller) {
    lv_timer_delete(poller);
  }
  poller = lv_timer_create(poll, POLL_MS, 0);
}

// ---------------------------------------------------------------------------------------- settings ---
static void chansPicked(lv_event_t* e) {
  cfg.chans = (uint8_t)lv_dropdown_get_selected((lv_obj_t*)lv_event_get_target(e));
  hal::save("deck", &cfg, sizeof cfg);
}

static void jogPicked(lv_event_t* e) {
  cfg.jog = (uint8_t)(9 + lv_dropdown_get_selected((lv_obj_t*)lv_event_get_target(e)));
  hal::save("deck", &cfg, sizeof cfg);
}

static void setupPage_(lv_obj_t* page) {
  const Theme& t = theme();
  if (hal::stickMode()) {
    fullscreen(true);
  }
  header(page, "DJ controller", deckPage);
  lv_obj_t* body = scroller(page);
  lv_obj_set_style_pad_row(body, 4, 0);
  auto text = [&](const char* s) {
    lv_obj_t* l = label(body, s, &lv_font_montserrat_12, t.dim);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(l, LV_PCT(100));
  };
  text("On the FM-1: HOME, SELECT to the BT row, ALGORITHM to fm1buddy, SAVE. The Bluetooth sign here lights up once it's connected.");
  auto pick = [&](const char* name, const char* opts, int sel, lv_event_cb_t cb) {
    lv_obj_t* r = listRow(body, 0, 0);
    lv_obj_t* l = label(r, name, &lv_font_montserrat_14, t.text);
    lv_obj_set_flex_grow(l, 1);
    lv_obj_t* dd = lv_dropdown_create(r);
    lv_dropdown_set_options(dd, opts);
    lv_dropdown_set_selected(dd, sel);
    lv_obj_set_width(dd, 130);
    lv_obj_add_event_cb(dd, cb, LV_EVENT_VALUE_CHANGED, 0);
  };
  pick("Buttons", "Ch 1, 2 (MDJ)\nCh 2, 3 (Ultra)", cfg.chans, chansPicked);
  pick("Jog wheels", "CC 9 (ring)\nCC 10 (top)", cfg.jog - 9, jogPicked);
  text(
      "If play, cue or sync do nothing, try the other channels, or teach MDJ each one (its settings page: SAVE on PLAY A "
      "... FILTER B, then touch it here). Two taps on an EQ, filter or tempo put it in the middle. MDJ doesn't say where "
      "its own controls are, so a fader takes effect once it's moved.");
}
