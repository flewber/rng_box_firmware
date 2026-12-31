#include "ui.h"
#include "config.h"
#include "display.h"
#include "anim.h"
#include "draw.h"
#include "modes.h"
#include "power.h"
#include "rtc.h"
#include "settings.h"
#include "timeutil.h"
#include "trng_store.h"
#include <trng.h>
#include "unlock.h"
#include "welcome.h"

namespace {
enum class Screen : uint8_t { Home, RngMenu, ModePage, Settings, SimMenu };
// Awake: interactive. Standby: the standby screen is up and HOLD was released, but the
// board is still powered (USB, no latch fitted); wakes are detected in software.
enum class Phase : uint8_t { Awake, Standby };

// Panel tag: what the panel shows when the board powers off, kept in the DS3231 scratch
// (rtc.h) so the next boot can re-render it into the old-frame RAM and use a partial
// refresh (T002) with no flash write. Layout (0.9.23): magic 7 | kind 2 | battery_low 1 |
// usb 1 | battery fill 5 (px, 31 = unknown) | data 16. The fill and usb bits let the clock
// face's battery icon (Clock settings > Show battery) be redrawn exactly. The magic changed
// from 0.9.22's 8-bit 0xA5 layout, so an old tag is ignored (one full refresh).
enum class PanelKind : uint8_t { None = 0, StandbyStatic = 1, StandbyClock = 2, White = 3 };
constexpr uint32_t TAG_MAGIC = 0x4B;
struct TagBattery { bool low; int8_t fill; bool usb; };

TagBattery tag_battery_now() {
  BatteryLevel b = power_battery_level(true);
  return {power_battery_low(), draw::battery_fill(b.pct, b.full), b.usb};
}

uint32_t make_tag(PanelKind k, const TagBattery& t, uint16_t data) {
  uint32_t f = t.fill < 0 ? 31 : (uint32_t)t.fill;
  return TAG_MAGIC << 25 | (uint32_t)k << 23 | (uint32_t)t.low << 22 | (uint32_t)t.usb << 21 | f << 16 | data;
}

using unlock::Feature;
const char* const HOME_ITEMS[] = {"Random Number Generators", "Clock", "Simulations"};
// D095 (Alec, 2026-12-24): while anything is locked, Home lists "Enter unlock code" as a
// fourth row (it moved here from Settings). The gear's cursor index follows the rows.
constexpr uint8_t HOME_UNLOCK = 3;
uint8_t home_rows() { return unlock::full() ? 3 : 4; }
uint8_t home_gear() { return home_rows(); }

// Simulations menu, alphabetical (D035). anim: index into anim.h, or LIFE for Game of Life.
constexpr int8_t LIFE = -1;
struct SimEntry { int8_t anim; Feature need; };
const SimEntry SIMS[] = {
    {3, Feature::CrystalGrowth}, {0, Feature::DayNight}, {5, Feature::ForestFire}, {LIFE, Feature::Life},
    {4, Feature::MazeSolve},     {2, Feature::MazeRule}, {1, Feature::Seeds}, {7, Feature::Seeds},  // 7 Stock ticker (D074)
};
constexpr uint8_t SIM_COUNT = sizeof SIMS / sizeof SIMS[0];
static_assert(SIM_COUNT == anim::COUNT, "every animation but Merry Christmas (a demo, D073), plus Life");

// RNG menu entries that need an unlock (Coin flip and Roll dice never do, D035).
bool rng_locked(uint8_t i) {
  return (i == (uint8_t)ModeId::Card && !unlock::has(Feature::Card)) ||
         (i == (uint8_t)ModeId::OneInN && !unlock::has(Feature::OneInN));
}

// Settings rows. Only what matters is listed (D035): "Enter unlock code" (on Home since D095) while anything is
// locked; Developer mode is a LOCKED row until the last code; the bench rows and "Convert
// to locked demo mode" only with developer mode on (D031).
enum SettingsItem : uint8_t { SET_ACTION, SET_ACTION_MODE, SET_STANDBY, SET_STANDBY_AFTER, SET_STANDBY_FULL, SET_FLIP_ANIM, SET_UNLOCK, SET_STORAGE,
                              SET_ABOUT, SET_DEVELOPER, SET_DIAL, SET_SETTLE, SET_QUEUE, SET_LATCH, SET_BATTERY, SET_DEMOS, SET_RELOCK,
                              SET_RESTORE, SET_COUNT };  // D100: SET_RESTORE listed after Storage
uint8_t settings_rows(uint8_t* rows) {
  uint8_t n = 0;
  for (uint8_t i = SET_ACTION; i < SET_FLIP_ANIM; i++) rows[n++] = i;  // D085: flip animations moved to the coin and card pages
  rows[n++] = SET_STORAGE;
  rows[n++] = SET_RESTORE;  // D100
  rows[n++] = SET_ABOUT;
  rows[n++] = SET_DEVELOPER;
  if (settings().developer)
    for (uint8_t i = SET_DIAL; i <= SET_RELOCK; i++) rows[n++] = i;
  return n;
}

Screen screen = Screen::Home;
Phase phase = Phase::Awake;
ModeId cur_mode = ModeId::Coin;
uint8_t home_sel = 0, rng_sel = 0, set_sel = 0, sim_sel = 0;
bool dirty = true;
bool picker_open = false;  // Settings > Action pop-up list
uint8_t picker_sel = 0;
bool after_open = false;   // Settings > Standby after pop-up list (D048)
uint8_t after_sel = 0;
bool full_open = false;    // Settings > Standby full refresh pop-up list (D052)
uint8_t full_sel = 0;
bool settle_open = false;  // Settings > Wait before power off pop-up list (Q56, developer)
uint8_t settle_sel = 0;
Refresh pending_hint = Refresh::Auto;
uint32_t last_input_ms = 0, last_alarm_poll_ms = 0;
uint32_t panel_tag = 0;
bool rtc_ok = false;
bool standby_armed = false;  // software standby wakes only after all buttons were released
Screen unlock_return = Screen::Home;  // where the unlock code (or About) page goes back to
// Settings > Storage mode (D060): the burn-in page, Yes / No, 20 s countdown.
bool storage_open = false;
uint8_t storage_sel = 0;          // 0 Yes (clear the screen), 1 No
uint32_t storage_until = 0;       // millis() when the highlighted choice is taken
uint8_t storage_shown_s = 0;      // the seconds left on the panel
constexpr uint32_t STORAGE_COUNTDOWN_MS = 20000;
enum PromptKind : uint8_t { PK_STORAGE, PK_LOCK, PK_RESTORE };  // D100, see open_prompt()
uint8_t prompt_kind = PK_STORAGE;
void open_prompt(uint8_t kind);
bool relock_open = false;    // Settings > Convert to locked demo mode: the confirm pop-up
// D054, T044, D065: the intro page that is up (0 none, 1 "click to begin", 2 controls,
// 3 overview). The splash plays between 1 and 2. Only a dial
// click moves on; the configured action never runs until the main menu (Alec, 2026-12-24).
uint8_t intro_page = 0;
void show_splash();
void wake(WakeSource w);
void open_mode(ModeId m);
bool welcome_due();
uint8_t relock_sel = 0;

// ---------- standby screens ----------

void render_standby_static(GFXcanvas1& c, bool battery_low) {
  const Settings& s = settings();
  draw::clear(c);
  draw::arrow_up(c, c.width() / 2, 16);  // the Action button is on top of the case
  draw::text_centered(c, "Press to", 150, draw::FONT_MED);
  draw::text_centered(c, action_name(s.default_action, s.action_slot), 200, draw::FONT_MED);
  draw::status(c, battery_low);
}

// Re-render what the panel shows after a cold boot, from the tag (T002 restore).
void restore_panel(uint32_t tag) {
  if ((tag >> 25) != TAG_MAGIC) return;
  PanelKind kind = (PanelKind)((tag >> 23) & 3);
  bool battery_low = (tag >> 22) & 1;
  bool usb = (tag >> 21) & 1;
  uint8_t f = (tag >> 16) & 31;
  int8_t fill = f > draw::BATTERY_FILL_MAX && f != draw::BATTERY_FILL_FULL ? -1 : (int8_t)f;
  uint16_t data = tag & 0xFFFF;
  GFXcanvas1& c = display_shown_canvas();
  switch (kind) {
    case PanelKind::StandbyStatic:
      render_standby_static(c, battery_low);
      break;
    case PanelKind::StandbyClock: {
      int64_t now;
      if (!rtc_ok || !rtc_read_unix(now)) return;
      int64_t m = now / 60;
      m -= (uint16_t)((uint16_t)m - data);  // most recent minute with these low 16 bits
      clock_render_standby(c, m, battery_low, fill, usb);
      break;
    }
    case PanelKind::White:
      draw::clear(c);
      break;
    default:
      return;
  }
  display_set_shown_valid(true);
}

// ---------- power-off / wake ----------

// The standby frame is on the panel and panel_tag describes it.
void sleep_now(bool minute_alarm) {
  settings_save();  // no-op unless something changed
  trng_store_sleep();  // D122: nothing on a clock minute, which never starts the queue
  if (!power_usb_present()) display_settle();  // before the switch-off mark, which starts a 2 s window
  if (rtc_ok) {
    rtc_scratch_write(panel_tag);
    rtc_set_minute_alarm(minute_alarm);
    rtc_mark_switch_off();    // after the alarm write, which clears the mark (0.9.52)
    rtc_clear_alarm_flags();  // SQW must be released or the latch stays on
  }
  power_release();  // returns only if still powered
  phase = Phase::Standby;
  standby_armed = false;
  input_flush();
}

// Alarm wake: one minute update of the standby clock (D015: full at the hour).
void minute_tick() {
  int64_t now;
  if (welcome_due() || settings().standby != StandbyStyle::Clock || !rtc_ok || !rtc_read_unix(now) || !rtc_time_valid()) {
    sleep_now(false);  // stray alarm or no time: static screen stays, alarm off
    return;
  }
  // D107: the countdown's last hour: stay awake on the clock page (it shows seconds).
  if (clock_y2038_final_hour(now)) {
    Serial.println("[ui] Y2038 last hour: awake on the clock");
    wake(WakeSource::PowerOn);
    open_mode(ModeId::Clock);
    return;
  }
  int64_t m = now / 60;
  TagBattery tb = tag_battery_now();
  clock_render_standby(display_canvas(), m, tb.low, tb.fill, tb.usb);
  // D052: full refresh every N local minutes (N divides 60, so always at :00), else partial
  const int64_t lm = local_from_utc(m * 60) / 60;
  display_present(lm % standby_full_min(settings().standby_full) == 0 ? Refresh::Full : Refresh::NoFull);
  panel_tag = make_tag(PanelKind::StandbyClock, tb, (uint16_t)m);
  sleep_now(true);
}

void leave_current() {
  if (screen == Screen::ModePage) {
    Mode& md = mode(cur_mode);
    md.leave();
    if (md.full_refresh_on_leave()) pending_hint = Refresh::Full;
  }
  if (screen == Screen::Settings) settings_save();
}

void enter_standby() {
  storage_open = false;
  picker_open = false;
  after_open = false;
  full_open = false;
  settle_open = false;
  leave_current();
  screen = Screen::Home;  // where the next button wake lands
  home_sel = 0;
  intro_page = 0;
  if (welcome_due()) {  // T044: locked and not yet introduced: the begin page, no clock
    welcome::draw_begin(display_canvas());
    display_present(Refresh::Full);
    pending_hint = Refresh::Auto;
    panel_tag = make_tag(PanelKind::None, TagBattery{false, -1, false}, 0);
    sleep_now(false);
    return;
  }
  TagBattery tb = tag_battery_now();
  bool clock = settings().standby == StandbyStyle::Clock;
  int64_t now;
  if (clock && rtc_ok && rtc_read_unix(now) && rtc_time_valid()) {
    clock_render_standby(display_canvas(), now / 60, tb.low, tb.fill, tb.usb);
    panel_tag = make_tag(PanelKind::StandbyClock, tb, (uint16_t)(now / 60));
  } else {
    clock = false;
    render_standby_static(display_canvas(), tb.low);
    panel_tag = make_tag(PanelKind::StandbyStatic, tb, 0);
  }
  display_present(pending_hint);
  pending_hint = Refresh::Auto;
  sleep_now(clock);
}

// D015 storage: all-white screen, no alarm, power off. D060: clear = false keeps a static
// standby frame instead (still no alarm, so the box stays off until a button).
void enter_storage(bool clear = true) {
  trng_store_drop();
  storage_open = false;
  picker_open = false;
  after_open = false;
  full_open = false;
  settle_open = false;
  leave_current();
  screen = Screen::Home;
  home_sel = 0;
  if (!clear) {
    TagBattery tb = tag_battery_now();
    render_standby_static(display_canvas(), tb.low);
    display_present(Refresh::Full);
    pending_hint = Refresh::Auto;
    panel_tag = make_tag(PanelKind::StandbyStatic, tb, 0);
    sleep_now(false);
    return;
  }
  draw::clear(display_canvas());
  display_present(Refresh::Full);
  pending_hint = Refresh::Auto;
  panel_tag = make_tag(PanelKind::White, TagBattery{false, -1, false}, 0);
  sleep_now(false);
}

// T040: the battery is empty. A page that says so (instead of a clock frozen at a wrong
// time when the SHIM finally cuts out), full refresh, alarm off, power off. Every button
// wake checks again (power_battery_empty), so after a charge the box wakes as usual.
void render_empty(GFXcanvas1& c) {
  draw::clear(c);
  const int16_t w = 120, h = 60, x = (c.width() - w) / 2 - 4, y = 40;
  for (int16_t i = 0; i < 4; i++) c.drawRect(x + i, y + i, w - 2 * i, h - 2 * i, draw::BLACK);
  c.fillRect(x + w, y + h / 2 - 12, 8, 24, draw::BLACK);  // terminal nub
  draw::text_centered(c, "Battery empty", 170, draw::FONT_BIG);
  draw::text_centered(c, "Charge over USB,", 220, draw::FONT_SMALL);
  draw::text_centered(c, "then press any button", 250, draw::FONT_SMALL);
  if (cfg::EMPTY_TEST_BUILD) draw::text_centered(c, "TEST BUILD: empty below 4.22 V", 290, draw::FONT_TINY);
}

void enter_empty() {
  trng_store_drop();
  render_empty(display_canvas());
  display_present(Refresh::Full);
  pending_hint = Refresh::Auto;
  panel_tag = make_tag(PanelKind::None, TagBattery{false, -1, false}, 0);  // next update: full
  screen = Screen::Home;
  home_sel = 0;
  sleep_now(false);
}

// 0.9.68: once a minute while awake, so a box left running (Life, a simulation) shows the page
// instead of dying mid-run. Not on the battery test page (it drains to 3.00 V on purpose).
void check_empty_awake() {
  static uint32_t last = 0;
  if (millis() - last < 60000) return;
  last = millis();
  if (screen == Screen::ModePage && cur_mode == ModeId::Battery) return;
  if (!power_battery_empty()) return;
  Serial.printf("[ui] battery empty while awake (VSYS under %u mV)\n", (unsigned)power_empty_mv());
  picker_open = after_open = full_open = settle_open = relock_open = false;
  intro_page = 0;
  leave_current();
  enter_empty();
}

// ---------- navigation ----------

void go(Screen s) {
  intro_page = 0;
  storage_open = false;
  picker_open = false;
  after_open = false;
  full_open = false;
  settle_open = false;
  leave_current();
  screen = s;
  dirty = true;
}

void open_mode(ModeId m) {
  leave_current();
  screen = Screen::ModePage;
  cur_mode = m;
  if (is_rng_mode(m)) rng_sel = (uint8_t)m;
  mode(m).enter();
  dirty = true;
}

// A LOCKED row was clicked, or Settings > Enter unlock code: the code page (D035).
void open_unlock(Screen back_to) {
  unlock_return = back_to;
  open_mode(ModeId::Unlock);
}

// The Simulations menu entry for an animation (anim.h index), or for Game of Life (LIFE).
const SimEntry* sim_entry(int8_t anim) {
  for (const SimEntry& e : SIMS) if (e.anim == anim) return &e;
  return nullptr;
}

bool action_locked(DefaultAction a, uint8_t slot) {
  switch (a) {
    case DefaultAction::Sim: { const SimEntry* e = sim_entry((int8_t)slot); return !e || !unlock::has(e->need); }
    case DefaultAction::Card: return !unlock::has(Feature::Card);
    case DefaultAction::OneInN: return !unlock::has(Feature::OneInN);
    case DefaultAction::LifeNewSeed:
    case DefaultAction::LifeLoadSlot: return !unlock::has(Feature::Life);
    default: return false;
  }
}

// Default action (D026): from standby, Home, the menus, and every page when the Action
// button is set to "always default". A locked target (only after a bench relock) flips a coin.
void run_action() {
  const Settings& s = settings();
  if (action_locked(s.default_action, s.action_slot)) { open_mode(ModeId::Coin); return; }
  if (s.default_action == DefaultAction::LifeLoadSlot) life_request_slot(s.action_slot);
  if (s.default_action == DefaultAction::Sim) sim_select(s.action_slot);
  open_mode(mode_for_action(s.default_action));
}

// First-use intro (D054, T044): in locked mode, until it has been gone through once, every
// wake (a button, or power-on from the SHIM button) starts it: the splash, the controls page,
// the overview page, then the main menu. While it is due, standby shows the begin page with
// the minute alarm off, so a box wrapped (or left) mid-intro shows the begin page again.
// Enter locked mode (and the bench U command) arms it.
bool welcome_due() { return unlock::level() == 0 && !settings().welcome_seen; }

void start_welcome() {
  Serial.println("[ui] first-use welcome");
  go(Screen::Home);
  home_sel = 0;
  intro_page = 1;  // D065: the splash comes after the first dial click
  pending_hint = Refresh::Full;
  dirty = true;
}

// The intro pages take only a dial click (it teaches the click) and, on the overview,
// Back to the controls page. Action held still goes to standby (the begin page). True if
// it took the event.
bool controls_event(Event e) {
  if (intro_page) {
    if (e == Event::ActionHold) return false;
    if (e == Event::Click && intro_page == 1) {
      show_splash();
      intro_page = 2;
      pending_hint = Refresh::Full;
      dirty = true;
    } else if (e == Event::Click && intro_page == 2) { intro_page = 3; dirty = true; }
    else if (e == Event::Back && intro_page == 3) { intro_page = 2; dirty = true; }
    else if (e == Event::Click) {
      settings().welcome_seen = 1;
      settings_save();
      go(Screen::Home);
      pending_hint = Refresh::Full;
    }
    return true;
  }
  if (!welcome_due()) return false;
  start_welcome();
  return true;
}

void wake(WakeSource w) {
  phase = Phase::Awake;
  trng_store_wake();  // D122
  last_input_ms = millis();
  if (rtc_ok) {
    rtc_scratch_write(0);  // panel content unknown if power is lost while awake
    rtc_clear_alarm_flags();
  }
  if (welcome_due()) start_welcome();  // T044: power-on too (the SHIM button on the wrapped box)
  else if (w == WakeSource::Action) run_action();
  else go(Screen::Home);
  dirty = true;
}

// ---------- Settings > Default action picker (pop-up lists over the Settings menu) ----------
// D058 (Alec, 2026-12-24): the first list is Flip a coin, Roll dice, Pick a card, Pick 1 in N,
// New simulation, and in developer mode Load Life slot. New simulation and Load Life slot open
// a second list over the first (every simulation, in the Simulations menu order; slots 0 to F).
// Back in the second list returns to the first.
enum PickTop : uint8_t { PT_COIN, PT_DICE, PT_CARD, PT_ONE, PT_SIM, PT_SLOT, PT_COUNT };
const char* const PICK_TOP_NAMES[PT_COUNT] = {"Flip a coin", "Roll dice", "Pick a card", "Pick 1 in N",
                                              "New simulation", "\x01Load Life slot"};
const DefaultAction PICK_TOP_ACTIONS[4] = {DefaultAction::Coin, DefaultAction::Dice, DefaultAction::Card,
                                           DefaultAction::OneInN};
uint8_t picker_sub = 0;     // 0: the first list; PT_SIM or PT_SLOT: that second list is open
uint8_t picker_sub_sel = 0;

uint8_t pick_top_count() { return settings().developer ? PT_COUNT : PT_SLOT; }
uint8_t pick_top_of(const Settings& s) {  // the first-list row the saved action sits under
  switch (s.default_action) {
    case DefaultAction::Dice: return PT_DICE;
    case DefaultAction::Card: return PT_CARD;
    case DefaultAction::OneInN: return PT_ONE;
    case DefaultAction::LifeNewSeed: case DefaultAction::Sim: return PT_SIM;
    case DefaultAction::LifeLoadSlot: return PT_SLOT;
    default: return PT_COIN;
  }
}
bool pick_top_locked(uint8_t r) {
  if (r == PT_CARD) return !unlock::has(Feature::Card);
  if (r == PT_ONE) return !unlock::has(Feature::OneInN);
  if (r == PT_SIM) return !unlock::has(Feature::Simulations);
  if (r == PT_SLOT) return !unlock::has(Feature::Life);
  return false;
}
// Second list, New simulation: row i is SIMS[i].
int sim_mark(const Settings& s) {
  if (s.default_action == DefaultAction::LifeNewSeed) { for (uint8_t i = 0; i < SIM_COUNT; i++) if (SIMS[i].anim == LIFE) return i; }
  if (s.default_action == DefaultAction::Sim) { for (uint8_t i = 0; i < SIM_COUNT; i++) if (SIMS[i].anim == (int8_t)s.action_slot) return i; }
  return -1;
}

void render_picker(GFXcanvas1& c) {
  const Settings& s = settings();
  const char* top[PT_COUNT];
  for (uint8_t r = 0; r < pick_top_count(); r++) top[r] = pick_top_locked(r) ? draw::LOCKED : PICK_TOP_NAMES[r];
  draw::popup(c, top, pick_top_count(), picker_sel, pick_top_of(s));
  if (picker_sub == PT_SIM) {
    const char* items[SIM_COUNT];
    for (uint8_t i = 0; i < SIM_COUNT; i++)
      items[i] = !unlock::has(SIMS[i].need) ? draw::LOCKED : SIMS[i].anim == LIFE ? "Game of Life" : anim::title(SIMS[i].anim);
    draw::popup(c, items, SIM_COUNT, picker_sub_sel, sim_mark(s));
  } else if (picker_sub == PT_SLOT) {
    static char names[16][12];
    const char* items[16];
    for (uint8_t i = 0; i < 16; i++) { snprintf(names[i], sizeof names[i], "Slot %X", i); items[i] = names[i]; }
    draw::popup(c, items, 16, picker_sub_sel, s.default_action == DefaultAction::LifeLoadSlot ? (s.action_slot & 0x0F) : -1);
  }
}

// Settings > Standby after (D048): pop-up in menu order 1 .. 32 min. Row i is minutes
// STANDBY_AFTER_MIN[i]; the stored code is shifted so 0 = 2 min (settings.h).
uint8_t after_row(uint8_t code) { return (code + 1) % STANDBY_AFTER_COUNT; }
uint8_t after_code(uint8_t row) { return (row + STANDBY_AFTER_COUNT - 1) % STANDBY_AFTER_COUNT; }

void render_after(GFXcanvas1& c) {
  static char names[STANDBY_AFTER_COUNT][12];
  const char* items[STANDBY_AFTER_COUNT];
  for (uint8_t i = 0; i < STANDBY_AFTER_COUNT; i++) {
    snprintf(names[i], sizeof names[i], "%u min", STANDBY_AFTER_MIN[i]);
    items[i] = names[i];
  }
  draw::popup(c, items, STANDBY_AFTER_COUNT, after_sel, after_row(settings().standby_after));
}

bool after_event(Event e) {
  if (!after_open) return false;
  if (e == Event::TurnCW && after_sel + 1 < STANDBY_AFTER_COUNT) after_sel++;
  else if (e == Event::TurnCCW && after_sel > 0) after_sel--;
  else if (e == Event::Click) { settings().standby_after = after_code(after_sel); after_open = false; }
  else if (e == Event::Back) after_open = false;
  dirty = true;
  return true;
}

// Settings > Standby full refresh (D052): pop-up 10 .. 60 min, stored as the row index.
void render_full(GFXcanvas1& c) {
  static char names[STANDBY_FULL_COUNT][12];
  const char* items[STANDBY_FULL_COUNT];
  for (uint8_t i = 0; i < STANDBY_FULL_COUNT; i++) {
    snprintf(names[i], sizeof names[i], "%u min", STANDBY_FULL_MIN[i]);
    items[i] = names[i];
  }
  draw::popup(c, items, STANDBY_FULL_COUNT, full_sel, settings().standby_full);
}

bool full_event(Event e) {
  if (!full_open) return false;
  if (e == Event::TurnCW && full_sel + 1 < STANDBY_FULL_COUNT) full_sel++;
  else if (e == Event::TurnCCW && full_sel > 0) full_sel--;
  else if (e == Event::Click) { settings().standby_full = full_sel; full_open = false; }
  else if (e == Event::Back) full_open = false;
  dirty = true;
  return true;
}

// Settings > Wait before power off (Q56, developer): pop-up 0 .. 4 s.
void render_settle(GFXcanvas1& c) {
  draw::popup(c, SETTLE_NAMES, SETTLE_COUNT, settle_sel, settle_idx(settings().settle_code));
}

bool settle_event(Event e) {
  if (!settle_open) return false;
  if (e == Event::TurnCW && settle_sel + 1 < SETTLE_COUNT) settle_sel++;
  else if (e == Event::TurnCCW && settle_sel > 0) settle_sel--;
  else if (e == Event::Click) { settings().settle_code = settle_code_of(settle_sel); settle_open = false; }
  else if (e == Event::Back) settle_open = false;
  dirty = true;
  return true;
}

// True if the picker took the event. Turn: move; click: choose (or open the second list);
// Back: up one list, or close unchanged. The Action button does nothing here.
bool picker_event(Event e) {
  if (!picker_open) return false;
  Settings& s = settings();
  if (picker_sub) {
    const uint8_t n = picker_sub == PT_SIM ? SIM_COUNT : 16;
    if (e == Event::TurnCW && picker_sub_sel + 1 < n) picker_sub_sel++;
    else if (e == Event::TurnCCW && picker_sub_sel > 0) picker_sub_sel--;
    else if (e == Event::Click) {
      if (picker_sub == PT_SIM) {
        const SimEntry& se = SIMS[picker_sub_sel];
        if (!unlock::has(se.need)) { picker_open = false; picker_sub = 0; open_unlock(Screen::Settings); return true; }
        if (se.anim == LIFE) { s.default_action = DefaultAction::LifeNewSeed; s.action_slot = 0; }
        else { s.default_action = DefaultAction::Sim; s.action_slot = (uint8_t)se.anim; }
      } else {
        s.default_action = DefaultAction::LifeLoadSlot;
        s.action_slot = picker_sub_sel;
      }
      picker_open = false;
      picker_sub = 0;
    } else if (e == Event::Back) picker_sub = 0;
    else if (e != Event::Action) return false;
    dirty = true;
    return true;
  }
  const uint8_t n = pick_top_count();
  if (e == Event::TurnCW && picker_sel + 1 < n) picker_sel++;
  else if (e == Event::TurnCCW && picker_sel > 0) picker_sel--;
  else if (e == Event::Click) {
    if (pick_top_locked(picker_sel)) { picker_open = false; open_unlock(Screen::Settings); return true; }
    if (picker_sel == PT_SIM) { picker_sub = PT_SIM; picker_sub_sel = sim_mark(s) < 0 ? 0 : sim_mark(s); }
    else if (picker_sel == PT_SLOT) {
      picker_sub = PT_SLOT;
      picker_sub_sel = s.default_action == DefaultAction::LifeLoadSlot ? (s.action_slot & 0x0F) : 0;
    } else {
      s.default_action = PICK_TOP_ACTIONS[picker_sel];
      s.action_slot = 0;
      picker_open = false;
    }
  }
  else if (e == Event::Back) picker_open = false;
  else if (e != Event::Action) return false;  // Hold, ActionHold: handled as usual
  dirty = true;
  return true;
}

void step(uint8_t& sel, uint8_t count, Event e) {
  if (e == Event::TurnCW && sel + 1 < count) sel++;
  if (e == Event::TurnCCW && sel > 0) sel--;
}

// Settings pages that must not be interrupted by the Action button (D026): a stray press
// or hold must not end a latch or battery test.
bool on_service_page() {
  return screen == Screen::ModePage &&
         (cur_mode == ModeId::Battery || cur_mode == ModeId::Latch || cur_mode == ModeId::Unlock ||
          cur_mode == ModeId::About);
}

// Settings > Enter locked mode (developer, D035; was "Convert to locked demo mode" until 0.9.69): a pop-up to confirm.
const char* const RELOCK_ITEMS[] = {"Cancel", "Yes, lock the box"};
bool relock_event(Event e) {
  if (!relock_open) return false;
  if (e == Event::TurnCW || e == Event::TurnCCW) relock_sel = e == Event::TurnCW ? 1 : 0;  // D039: CW down
  else if (e == Event::Click) {
    relock_open = false;
    if (relock_sel == 1) { open_prompt(PK_LOCK); return true; }  // D100: restore defaults first?
  } else if (e == Event::Back) relock_open = false;
  else if (e != Event::Action) return false;
  dirty = true;
  return true;
}

// D060 / D100: one countdown prompt, used three ways. The highlighted choice is taken after
// 20 s; a turn moves it and restarts the countdown; click takes it; Back is the safe way out.
//   Storage mode:            Yes (default) clear the screen and store / No back
//   Restore all defaults?    after "Yes, lock the box": Yes restore, then lock / No lock as is /
//                            Cancel (default) do not lock
//   Settings > Restore all defaults: Yes restore / No (default) back
uint8_t prompt_opts() { return prompt_kind == PK_LOCK ? 3 : 2; }
void open_prompt(uint8_t kind) {
  prompt_kind = kind;
  storage_open = true;
  storage_sel = kind == PK_STORAGE ? 0 : kind == PK_LOCK ? 2 : 1;
  storage_until = millis() + STORAGE_COUNTDOWN_MS;
  storage_shown_s = STORAGE_COUNTDOWN_MS / 1000;
  dirty = true;
}

void render_storage(GFXcanvas1& c) {
  draw::clear(c);
  static const char* const STORE[] = {"E-ink displays can be affected by", "burn-in. When storing for months, it",
                                      "is best to store with a clear screen.", "", "Clear the screen for storage?"};
  static const char* const LOCK[] = {"Yes: every setting back to its default,", "then lock the box.",
                                     "No: lock the box, keep the settings.", "Cancel: do not lock."};
  static const char* const RESTORE[] = {"Every setting goes back to its default.", "Unlock codes, dial direction, time zone",
                                        "and clock layout stay as they are.", "Coin and card histories are cleared."};
  const char* const* L = prompt_kind == PK_STORAGE ? STORE : prompt_kind == PK_LOCK ? LOCK : RESTORE;
  const int nl = prompt_kind == PK_STORAGE ? 5 : 4;
  draw::title(c, prompt_kind == PK_STORAGE ? "Storage mode" : "Restore all defaults?");
  int16_t y = 76;
  for (int i = 0; i < nl; i++) { if (*L[i]) draw::text_at(c, L[i], 12, y, draw::FONT_TINY); y += *L[i] ? 22 : 10; }
  static const char* const NAMES[3] = {"Yes", "No", "Cancel"};
  if (prompt_opts() == 3) {
    for (int i = 0; i < 3; i++) draw::button(c, NAMES[i], 16 + i * 128, 188, 112, 44, storage_sel == i);
  } else {
    draw::button(c, "Yes", 60, 188, 120, 44, storage_sel == 0);
    draw::button(c, "No", 220, 188, 120, 44, storage_sel == 1);
  }
  c.drawFastHLine(0, draw::MENU_FOOTER_Y, c.width(), draw::BLACK);
  char f[40];
  snprintf(f, sizeof f, "%s in %u s", NAMES[storage_sel], (unsigned)storage_shown_s);
  draw::text_centered(c, f, c.height() - 10, draw::FONT_SMALL);
}

// Enter locked mode, after the prompt (D035, T044; D100 clears the coin and card histories).
void do_lock() {
  unlock::relock();
  rng_clear_histories();
  settings_save();
  Serial.println("[ui] entered locked mode: begin page, power off");
  home_sel = 0;
  set_sel = 0;
  enter_standby();  // T044: the begin page, alarm off; now switch the SHIM off and wrap
}

void storage_choose() {
  storage_open = false;
  dirty = true;
  const uint8_t k = storage_sel;
  switch (prompt_kind) {
    case PK_STORAGE: if (k == 0) enter_storage(); break;  // No: back to Settings (D067)
    case PK_LOCK:
      if (k == 2) break;  // Cancel: not locked
      if (k == 0) { restore_defaults(); rng_clear_histories(); }
      do_lock();
      break;
    case PK_RESTORE:
      if (k == 0) { restore_defaults(); rng_clear_histories(); settings_save(); Serial.println("[ui] all defaults restored"); }
      break;
  }
}

bool storage_event(Event e) {
  if (!storage_open) return false;
  if (e == Event::TurnCW || e == Event::TurnCCW) {  // D039: CW = right
    if (e == Event::TurnCW && storage_sel + 1 < prompt_opts()) storage_sel++;
    if (e == Event::TurnCCW && storage_sel > 0) storage_sel--;
    storage_until = millis() + STORAGE_COUNTDOWN_MS;
  } else if (e == Event::Click) { storage_choose(); return true; }
  else if (e == Event::Back) storage_open = false;
  else if (e != Event::Action) return false;  // Hold, ActionHold: as usual
  dirty = true;
  return true;
}

// Called every loop pass: redraw when the shown seconds change, choose at 0.
void storage_tick(uint32_t now) {
  if (!storage_open) return;
  const int32_t left = (int32_t)(storage_until - now);
  if (left <= 0) { storage_choose(); return; }
  const uint8_t sec = (uint8_t)((left + 999) / 1000);
  if (sec != storage_shown_s) { storage_shown_s = sec; dirty = true; }
}

void handle(Event e) {
  if (controls_event(e)) return;
  if (e == Event::Hold) {  // D006: dial hold = Home, from anywhere, unless the page uses it
    if (screen == Screen::ModePage && mode(cur_mode).takes_hold()) {
      mode(cur_mode).on_event(e);
      dirty = true;
      return;
    }
    go(Screen::Home);
    return;
  }
  if (e == Event::ActionHold) {  // D027: Action held 5 s = standby, from anywhere
    if (!on_service_page()) enter_standby();
    return;
  }
  // D026 "always default": the Action button runs the default action on every page,
  // mode pages included (the dial click still acts inside the mode).
  if (e == Event::Action && screen == Screen::ModePage &&
      (settings().action_always || mode(cur_mode).action_is_default()) && !on_service_page()) {
    run_action();
    return;
  }
  switch (screen) {
    case Screen::Home:
      if (home_sel > home_gear()) home_sel = home_gear();
      if (e == Event::TurnCW || e == Event::TurnCCW) { step(home_sel, home_gear() + 1, e); dirty = true; }
      else if (e == Event::Click) {
        if (home_sel == 0) go(Screen::RngMenu);
        else if (home_sel == 1) open_mode(ModeId::Clock);
        else if (home_sel == 2) unlock::has(Feature::Simulations) ? go(Screen::SimMenu) : open_unlock(Screen::Home);
        else if (home_sel == HOME_UNLOCK && home_sel < home_gear()) open_unlock(Screen::Home);
        else { set_sel = 0; go(Screen::Settings); }
      }  // D108: Back on Home does nothing (standby there confused people; Action held 5 s still does it)
      else if (e == Event::Action) run_action();
      break;
    case Screen::RngMenu:
      if (e == Event::TurnCW || e == Event::TurnCCW) { step(rng_sel, RNG_MODE_COUNT, e); dirty = true; }
      else if (e == Event::Click) rng_locked(rng_sel) ? open_unlock(Screen::RngMenu) : open_mode((ModeId)rng_sel);
      else if (e == Event::Back) go(Screen::Home);
      else if (e == Event::Action) run_action();  // D026
      break;
    case Screen::SimMenu:
      if (e == Event::TurnCW || e == Event::TurnCCW) { step(sim_sel, SIM_COUNT, e); dirty = true; }
      else if (e == Event::Click) {
        const SimEntry& se = SIMS[sim_sel];
        if (!unlock::has(se.need)) open_unlock(Screen::SimMenu);
        else if (se.anim == LIFE) open_mode(ModeId::Life);
        else { sim_select((uint8_t)se.anim); open_mode(ModeId::Sim); }
      } else if (e == Event::Back) go(Screen::Home);
      else if (e == Event::Action) run_action();  // D026
      break;
    case Screen::Settings: {
      Settings& s = settings();
      if (picker_event(e) || after_event(e) || full_event(e) || settle_event(e) || relock_event(e) || storage_event(e)) break;
      uint8_t rows[SET_COUNT], n = settings_rows(rows);
      if (set_sel >= n) set_sel = n - 1;
      const uint8_t item = rows[set_sel];
      if (e == Event::TurnCW || e == Event::TurnCCW) { step(set_sel, n, e); dirty = true; }
      else if (e == Event::Click) {
        if (item == SET_ACTION) { picker_open = true; picker_sub = 0; picker_sel = pick_top_of(s); if (picker_sel >= pick_top_count()) picker_sel = 0; }
        else if (item == SET_ACTION_MODE) s.action_always = !s.action_always;
        else if (item == SET_STANDBY)
          s.standby = s.standby == StandbyStyle::Static ? StandbyStyle::Clock : StandbyStyle::Static;
        else if (item == SET_STANDBY_AFTER) { after_open = true; after_sel = after_row(s.standby_after); }
        else if (item == SET_STANDBY_FULL) { full_open = true; full_sel = s.standby_full; }
        else if (item == SET_FLIP_ANIM) s.flip_anim = !s.flip_anim;
        else if (item == SET_UNLOCK) { open_unlock(Screen::Settings); return; }
        else if (item == SET_DEVELOPER) {
          if (!unlock::has(Feature::Developer)) { open_unlock(Screen::Settings); return; }
          s.developer = !s.developer;
          if (set_sel >= settings_rows(rows)) set_sel = 0;
        }
        else if (item == SET_DIAL) s.dial_reversed = !s.dial_reversed;
        else if (item == SET_SETTLE) { settle_open = true; settle_sel = settle_idx(s.settle_code); }
        else if (item == SET_LATCH) { open_mode(ModeId::Latch); return; }      // T004/T022
        else if (item == SET_BATTERY) { open_mode(ModeId::Battery); return; }  // T026
        else if (item == SET_DEMOS) { open_mode(ModeId::Demo); return; }      // T025, T028
        else if (item == SET_RELOCK) { relock_open = true; relock_sel = 0; }
        else if (item == SET_RESTORE) open_prompt(PK_RESTORE);
        else if (item == SET_STORAGE) {
          open_prompt(PK_STORAGE);
        }
        else if (item == SET_ABOUT) { unlock_return = Screen::Settings; open_mode(ModeId::About); return; }
        dirty = true;
      } else if (e == Event::Back) go(Screen::Home);  // saves on leave
      else if (e == Event::Action) run_action();  // D026
      break;
    }
    case Screen::ModePage: {
      Mode& md = mode(cur_mode);
      if (md.on_event(e)) {
        dirty = true;
        if (cur_mode == ModeId::About && about_wants_code()) { open_unlock(Screen::Settings); break; }
        if (md.finished()) {  // the unlock code page is done (D035)
          // D069 (Alec, 2026-12-24): after a valid code (its Unlocked! page, or the last code's
          // source code pages), the main menu, wherever the code page was opened from.
          if (cur_mode == ModeId::Unlock && (unlock_mode_unlocked_all() || unlock_mode_unlocked_any())) { home_sel = 0; go(Screen::Home); }
          else go(unlock_return);
        }
        break;
      }
      if (e == Event::Back)
        go(is_rng_mode(cur_mode) ? Screen::RngMenu : is_settings_mode(cur_mode) ? Screen::Settings
           : is_sim_mode(cur_mode) ? Screen::SimMenu : Screen::Home);
      else if (e == Event::Click || e == Event::Action) { md.generate(); dirty = true; }
      break;
    }
  }
}

void render(GFXcanvas1& c) {
  if (intro_page == 1) { welcome::draw_start(c); return; }
  if (intro_page == 2) { welcome::draw_controls(c); return; }
  if (intro_page == 3) { welcome::draw_overview(c); return; }
  draw::clear(c);
  switch (screen) {
    case Screen::Home: {
      draw::title(c, "RNG box", draw::TITLE_ICON_W);
      const char* items[4] = {HOME_ITEMS[0], HOME_ITEMS[1], unlock::has(Feature::Simulations) ? HOME_ITEMS[2] : draw::LOCKED,
                              "Enter unlock code"};
      const uint8_t n = home_rows();
      if (home_sel > home_gear()) home_sel = home_gear();
      draw::menu(c, items, n, home_sel < n ? home_sel : -1, 70, c.width() - 28);  // the gear sits below these rows
      draw::gear(c, home_sel == home_gear());
      break;
    }
    case Screen::RngMenu: {
      const char* items[RNG_MODE_COUNT];
      for (uint8_t i = 0; i < RNG_MODE_COUNT; i++) items[i] = rng_locked(i) ? draw::LOCKED : mode((ModeId)i).title();
      draw::menu_page(c, "Random Number Generators", items, RNG_MODE_COUNT, rng_sel);
      break;
    }
    case Screen::SimMenu: {
      const char* items[SIM_COUNT];
      for (uint8_t i = 0; i < SIM_COUNT; i++)
        items[i] = !unlock::has(SIMS[i].need) ? draw::LOCKED : SIMS[i].anim == LIFE ? "Game of Life" : anim::title(SIMS[i].anim);
      draw::menu_page(c, "Simulations", items, SIM_COUNT, sim_sel);
      break;
    }
    case Screen::Settings: {
      const Settings& s = settings();
      static char lines[SET_COUNT][44] = {};
      snprintf(lines[SET_ACTION], 44, "Default action: %s", action_name(s.default_action, s.action_slot));
      snprintf(lines[SET_ACTION_MODE], 44, "Action button: %s", s.action_always ? "default action" : "page dependent");
      snprintf(lines[SET_STANDBY], 44, "Standby: %s", s.standby == StandbyStyle::Clock ? "clock" : "static");
      snprintf(lines[SET_STANDBY_AFTER], 44, "Standby after: %u min", standby_after_min(s.standby_after));
      snprintf(lines[SET_STANDBY_FULL], 44, "Standby full refresh: %u min", standby_full_min(s.standby_full));
      snprintf(lines[SET_FLIP_ANIM], 44, "RNG flip animations: %s", s.flip_anim ? "true" : "false");
      snprintf(lines[SET_DIAL], 44, "%cDial direction: %s", draw::DEV, s.dial_reversed ? "reversed" : "normal");
      snprintf(lines[SET_SETTLE], 44, "%cWait before power off: %s", draw::DEV, SETTLE_NAMES[settle_idx(s.settle_code)]);
      {  // D122: how full the queue is, and rejected blocks since power-on; a click redraws
        const trng_stats_t ts = trng_get_stats();
        snprintf(lines[SET_QUEUE], 44, "%cRandom queue: %lu%%, %lu bad", draw::DEV,
                 (unsigned long)((trng_queue_level() + 5) * 100 / TRNG_QUEUE_WORDS), (unsigned long)ts.blocks_failed);
      }
      snprintf(lines[SET_UNLOCK], 44, "Enter unlock code");
      snprintf(lines[SET_DEVELOPER], 44, "%cDeveloper mode: %s", draw::DEV, s.developer ? "true" : "false");
      snprintf(lines[SET_RELOCK], 44, "%cEnter locked mode", draw::DEV);
      snprintf(lines[SET_LATCH], 44, "%cWake circuit test", draw::DEV);
      snprintf(lines[SET_BATTERY], 44, "%cBattery test", draw::DEV);
      snprintf(lines[SET_DEMOS], 44, "%cHard coded demos", draw::DEV);
      snprintf(lines[SET_STORAGE], 44, "Storage mode");
      snprintf(lines[SET_RESTORE], 44, "Restore all defaults");
      snprintf(lines[SET_ABOUT], 44, "About");
      uint8_t rows[SET_COUNT], n = settings_rows(rows);
      if (set_sel >= n) set_sel = n - 1;
      const char* items[SET_COUNT];
      for (uint8_t i = 0; i < n; i++)
        items[i] = rows[i] == SET_DEVELOPER && !unlock::has(Feature::Developer) ? draw::LOCKED : lines[rows[i]];
      if (storage_open) { render_storage(c); return; }  // a page of its own, no battery icon
      draw::menu_page(c, "Settings", items, n, set_sel);
      if (picker_open) render_picker(c);
      if (after_open) render_after(c);
      if (full_open) render_full(c);
      if (settle_open) render_settle(c);
      if (relock_open) draw::popup(c, RELOCK_ITEMS, 2, relock_sel, -1);
      break;
    }
    case Screen::ModePage:
      mode(cur_mode).render(c);
      draw::status(c, power_battery_low());
      return;
  }
  // Menu screens: battery level, top right (D032). The Settings pop-up starts below it.
  BatteryLevel b = power_battery_level();
  draw::battery_icon(c, b.pct, b.usb, b.full, power_battery_low());
}

void standby_poll() {
  uint8_t b = input_raw_buttons();
  if (!standby_armed) {  // e.g. Back on Home acts on press and may still be held
    standby_armed = b == 0;
    b = 0;
  }
  if (b) {
    input_suppress_held();
    wake(input_wake_from(b));
    return;
  }
  uint32_t now = millis();
  if (rtc_ok && now - last_alarm_poll_ms >= 250) {
    last_alarm_poll_ms = now;
    if (rtc_alarm2_fired()) minute_tick();
  }
  delay(5);
}

// Startup splash (D017, D035): the emblem and "Created by Alec", for 3 s, on a cold boot
// (power on: battery connected or back from empty, or the power button) once the box is
// fully unlocked; and first on the first-use welcome in locked demo mode (D054).
void show_splash() {
  GFXcanvas1& c = display_canvas();
  draw::clear(c);
  draw::emblem_centered(c, 20);
  draw::text_centered(c, "Created by Alec", 270, draw::FONT_MED);
  display_present(Refresh::Full);
  delay(3000);
  input_flush();
}
}  // namespace

constexpr int32_t SPLASH_AFTER_OFF_S = 24 * 3600;  // D064: a day
void ui_boot(WakeSource w, uint32_t tag, bool rtc_ok_) {
  rtc_ok = rtc_ok_;
  restore_panel(tag);
  // A latch test switched the box off: this wake is its result (before the alarm path,
  // which would otherwise treat an alarm-test wake as a minute tick).
  if (latch_test_boot(w, rtc_ok)) {
    Serial.println("[ui] latch test result");
    wake(WakeSource::PowerOn);
    open_mode(ModeId::Latch);
    return;
  }
  // The power sink is in the expansion slot (T026): this is a battery test rig, so open
  // the logger at once (a brownout must not end a run). Never with the RTC fitted: then
  // the box boots as usual and the test waits for Settings > Battery test. Checked before
  // the alarm: without the latch the board stays powered, so the minute alarm flag can be
  // set at any boot.
  if (!rtc_ok && battery_resume_at_boot()) {
    Serial.println("[ui] power sink fitted: opening the battery test");
    if (rtc_ok) rtc_set_minute_alarm(false);
    wake(WakeSource::PowerOn);
    open_mode(ModeId::Battery);
    return;
  }
  // T040: empty battery wins over the minute tick and any button.
  if (power_battery_empty()) {
    Serial.printf("[ui] battery empty (VSYS under %u mV): empty page, alarm off\n", (unsigned)power_empty_mv());
    enter_empty();
    return;
  }
  if (w == WakeSource::Alarm) {
    minute_tick();
    return;  // still powered: standby phase continues in ui_loop
  }
  // T043 (0.9.69): only on a real cold boot. A wake with no button seen after the box
  // switched itself off cleanly (the tag holds a standby frame) is a button press too quick
  // or too chattery to catch, not a power-on: a 3 s splash with a full refresh there looked
  // like the box ignoring the press. Power lost while awake (battery or SHIM switched while
  // on) leaves tag 0, so that boot still shows it.
  // D064 (Alec, 2026-12-24): also after a long time off. The RTC keeps the time of the
  // last clean switch-off (rtc_mark_switch_off, every standby and every minute tick), so a
  // power-on SPLASH_AFTER_OFF_S or more after it (SHIM off for days, a flat battery that
  // got charged, a static standby left alone) gets the splash too. The mark wraps every
  // 24.3 days (21 bits of seconds), so after a month off there is about a 1 in 24 chance
  // that it reads as recent and the splash is skipped. A button seen at boot never shows it.
  const bool clean_off = (tag >> 25) == TAG_MAGIC;
  const int32_t off_s = rtc_ok ? rtc_since_switch_off() : -1;
  const bool long_off = off_s < 0 || off_s >= SPLASH_AFTER_OFF_S;
  if (w == WakeSource::PowerOn && unlock::full() && (!clean_off || long_off)) show_splash();
  wake(w);
}

// USB serial debug commands (bench only; the box never sends anything anywhere):
//   s           dump the frame on the panel: "SCREEN 400 300", 300 hex lines (raw buffer,
//               rotated 180 degrees like the canvas), "END"; tools/screenshot.py makes a PNG
//   r l k h b g inject dial right (CW), left (CCW), click, hold, Back, Action (in standby:
//               wake)
//   B           dump the battery test log as CSV (T026, tools/battery_log.py)
//   L           toggle the battery test's GP14 load board (bench check)
//   D           50,000 dice rolls (current number of dice) for statistics, tools/dice_stats.py
//   P           print raw button levels on every change for 20 s (wiring check)
//   Y / y       show "18:88" / "8:88" on the clock face until the next redraw (spacing check)
//   G           T036: 4-grey test frame (bands, names, checkerboard strip); prints its time
//   H           T036: a partial update on top (a black box in the middle) to see whether
//               grey pixels the partial does not touch keep their grey
//   U           bench preview of locked demo mode: unlock level 0, developer mode stays on,
//               first-use welcome armed (D054)
//   W           0.9.54 watchdog test: hang with interrupts off; the chip must reboot within 8 s
//   T<unix>     0.9.61: set the RTC to this Unix time (UTC), e.g. from a synced laptop clock
//   Q           D122: random queue level, block counts and byte statistics (no bits printed)
//   E           T040: show the battery empty page (preview only: stays awake, next input redraws)
// All of them work only with developer mode on (D031); otherwise input is read and dropped.
static Event serial_debug() {
  if (!settings().developer) {
    while (Serial.available()) Serial.read();
    return Event::None;
  }
  while (Serial.available()) {
    char ch = Serial.read();
    switch (ch) {
      case 'T': {  // T<unix seconds>, then newline
        int64_t v = 0;
        uint32_t t0 = millis();
        while (millis() - t0 < 500) {
          if (!Serial.available()) { delay(1); continue; }
          char d = Serial.read();
          if (d < '0' || d > '9') break;
          v = v * 10 + (d - '0');
        }
        bool ok = v > 1700000000LL && rtc_set_unix(v);
        Serial.printf("[rtc] set %lld: %s\n", (long long)v, ok ? "ok" : "FAILED");
        if (ok) dirty = true;
        break;
      }
      case 'W':
        Serial.println("[wdog] test: hanging with interrupts off");
        Serial.flush();
        delay(50);
        __asm volatile("cpsid i");
        for (;;) {}
      case 'G': {
        const uint32_t ms = display_grey_test();
        Serial.printf("[grey] 4-grey refresh %lu ms\n", (unsigned long)ms);
        break;
      }
      case 'H': {
        GFXcanvas1& c = display_canvas();
        memcpy(c.getBuffer(), display_shown_canvas().getBuffer(), 400 * 300 / 8);
        c.fillRect(110, 110, 180, 80, draw::BLACK);
        const uint32_t t0 = millis();
        display_present(Refresh::NoFull);
        Serial.printf("[grey] partial on top %lu ms\n", (unsigned long)(millis() - t0));
        break;
      }
      case 'Q': {  // D122: state of the random queue, and a byte count over what is in it
        const trng_stats_t ts = trng_get_stats();
        const uint32_t n = trng_queue_level();
        static uint32_t bins[256];
        memset(bins, 0, sizeof bins);
        uint32_t ones = 0;
        for (uint32_t i = 0; i < n; i++) {
          const uint32_t w = trng_queue_peek(i);
          ones += __builtin_popcount(w);
          for (int k = 0; k < 4; k++) bins[w >> (8 * k) & 255]++;
        }
        const float e = n * 4 / 256.0f;
        float chi = 0;
        for (int i = 0; n && i < 256; i++) chi += (bins[i] - e) * (bins[i] - e) / e;
        Serial.printf("[trng] queue %lu of %lu words, %s; blocks ok %lu, bad %lu, faults %lu; ones %.3f%%, bytes chi2 %.1f (expect 255, sd 23); t %lu ms\n",
                      (unsigned long)n, (unsigned long)TRNG_QUEUE_WORDS, trng_queue_filling() ? "filling" : "idle",
                      (unsigned long)ts.blocks_ok, (unsigned long)ts.blocks_failed, (unsigned long)ts.faults,
                      n ? 100.0f * ones / (n * 32) : 0.0f, chi, (unsigned long)millis());
        break;
      }
      case 'E':
        render_empty(display_canvas());
        display_present(Refresh::Full);
        Serial.println("[ui] bench: battery empty page shown (preview)");
        break;
      case 'U':
        settings().unlocked_mask = 0;
        settings().welcome_seen = 0;  // D054: the next input shows the first-use welcome
        settings_save();
        Serial.println("[ui] bench: unlock level 0, developer mode kept on, welcome armed");
        go(Screen::Home);
        break;
      case 'r': return Event::TurnCW;
      case 'l': return Event::TurnCCW;
      case 'k': return Event::Click;
      case 'h': return Event::Hold;
      case 'b': return Event::Back;
      case 'g': return Event::Action;
      case 'B': battery_dump(Serial); break;
      case 'L': battery_ext_toggle(); break;
      case 'D': dice_dump(Serial, 50000); break;
      case 'P': {  // raw button levels for 20 s, printed on every change (wiring check)
        uint8_t last = 0xFF;
        uint32_t t0 = millis();
        Serial.println("[pins] raw buttons for 20 s (1 = pressed, i.e. pin low)");
        while (millis() - t0 < 20000) {
          uint8_t m = input_raw_buttons();
          if (m != last) {
            Serial.printf("[pins] %6lu ms  dial %d  action(GP%d) %d  back %d\n", (unsigned long)(millis() - t0),
                          !!(m & BTN_DIAL), cfg::PIN_ACTION, !!(m & BTN_ACTION), !!(m & BTN_BACK));
            last = m;
          }
          delay(1);
        }
        Serial.println("[pins] done");
        break;
      }
      case 'Y':  // spacing check: "18:88" or "8:88" on the clock face until the next redraw
      case 'y':
        clock_render_test(display_canvas(), ch == 'Y' ? "18:88" : "8:88");
        display_present(Refresh::Auto);
        break;
      case 's': {
        const uint8_t* buf = display_shown_canvas().getBuffer();
        const int row = 400 / 8;
        Serial.println("SCREEN 400 300");
        for (int y = 0; y < 300; y++) {
          for (int x = 0; x < row; x++) Serial.printf("%02X", buf[y * row + x]);
          Serial.println();
        }
        Serial.println("END");
        break;
      }
      default: break;
    }
  }
  return Event::None;
}

void ui_loop() {
  trng_queue_service();  // D122
  if (phase == Phase::Standby) {
    // Screenshots work in standby. An injected Action wakes like the Action button;
    // any other injected input wakes like the dial.
    Event e = serial_debug();
    if (e != Event::None) {
      Serial.println("[ui] injected wake");
      wake(e == Event::Action ? WakeSource::Action : WakeSource::Dial);
      return;
    }
    standby_poll();
    return;
  }
  check_empty_awake();
  if (phase == Phase::Standby) return;  // still powered after the empty page (USB, no latch)
  uint32_t now = millis();
  // 0.6.0: apply every input that arrived during the last refresh before drawing again,
  // so a quick dial spin or a tap during a refresh lands on the next frame (input.cpp).
  for (int i = 0; i < 16; i++) {
    Event e = input_poll(now);
    if (e == Event::None) e = serial_debug();
    if (e == Event::None) break;
    last_input_ms = now;
    handle(e);
    // Debug trace over USB serial (nothing is sent anywhere else).
    static const char* const EV[] = {"none", "cw", "ccw", "click", "hold", "back", "action", "action hold"};
    static const char* const SC[] = {"home", "rng menu", "mode page", "settings", "simulations"};
    Serial.printf("[ui] %s -> %s%s%s\n", EV[(int)e], phase == Phase::Standby ? "standby" : SC[(int)screen],
                  screen == Screen::ModePage && phase != Phase::Standby ? ": " : "",
                  screen == Screen::ModePage && phase != Phase::Standby ? mode(cur_mode).title() : "");
    if (phase == Phase::Standby) return;
  }
  if (screen == Screen::ModePage && mode(cur_mode).tick(now)) dirty = true;
  // D093: a page can finish on its own (the Merry Christmas greeting after the last code).
  if (screen == Screen::ModePage && cur_mode == ModeId::Unlock && mode(cur_mode).finished()) {
    if (unlock_mode_unlocked_all() || unlock_mode_unlocked_any()) { home_sel = 0; go(Screen::Home); }
    else go(unlock_return);
  }
  storage_tick(now);
  if (phase == Phase::Standby) return;
  // USB plugged in or out: redraw a menu screen so the icon's bolt and level follow
  // (D032). GP24 is a plain GPIO read; it must read the same twice, 100 ms apart.
  static bool usb_shown = power_usb_present(), usb_last = usb_shown;
  static uint32_t usb_poll_ms = 0;
  if (now - usb_poll_ms >= 100) {
    usb_poll_ms = now;
    bool u = power_usb_present();
    if (u == usb_last && u != usb_shown) {
      usb_shown = u;
      if (screen != Screen::ModePage || cur_mode == ModeId::Clock) {
        power_battery_level(true);
        dirty = true;
      }
    }
    usb_last = u;
    // The pack reached (or left) "full" on USB: redraw so the check mark follows.
    static bool full_shown = false;
    bool f = power_battery_level().full;
    if (f != full_shown) {
      full_shown = f;
      if (screen != Screen::ModePage || cur_mode == ModeId::Clock || cur_mode == ModeId::Battery) dirty = true;
    }
  }
  if (dirty) {
    dirty = false;
    render(display_canvas());
    Refresh h = pending_hint;
    if (screen == Screen::ModePage) {
      Refresh mh = mode(cur_mode).refresh_hint();
      if (h == Refresh::Auto) h = mh;
    }
    pending_hint = Refresh::Auto;
    display_present(h);
  }
  uint32_t timeout = screen == Screen::ModePage ? mode(cur_mode).idle_timeout_ms() : standby_after_ms();
  if (millis() - last_input_ms >= timeout) enter_standby();
}
