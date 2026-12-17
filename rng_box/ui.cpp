#include "ui.h"
#include "config.h"
#include "display.h"
#include "anim.h"
#include "draw.h"
#include "modes.h"
#include "power.h"
#include "rtc.h"
#include "settings.h"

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
  return {power_battery_low(), draw::battery_fill_px(b.pct), b.usb};
}

uint32_t make_tag(PanelKind k, const TagBattery& t, uint16_t data) {
  uint32_t f = t.fill < 0 ? 31 : (uint32_t)t.fill;
  return TAG_MAGIC << 25 | (uint32_t)k << 23 | (uint32_t)t.low << 22 | (uint32_t)t.usb << 21 | f << 16 | data;
}

const char* const HOME_ITEMS[] = {"Random Number Generators", "Clock", "Simulations"};
constexpr uint8_t SIM_COUNT = 1 + anim::COUNT;  // Game of Life, then the animations
constexpr uint8_t HOME_GEAR = 3;  // cursor index of the gear
enum SettingsItem : uint8_t { SET_ACTION, SET_ACTION_MODE, SET_STANDBY, SET_FLIP_ANIM, SET_DIAL, SET_LATCH, SET_BATTERY, SET_DEMOS, SET_STORAGE, SET_ABOUT, SET_COUNT };

Screen screen = Screen::Home;
Phase phase = Phase::Awake;
ModeId cur_mode = ModeId::Coin;
uint8_t home_sel = 0, rng_sel = 0, set_sel = 0, sim_sel = 0;
bool dirty = true;
bool picker_open = false;  // Settings > Action pop-up list
uint8_t picker_sel = 0;
Refresh pending_hint = Refresh::Auto;
uint32_t last_input_ms = 0, last_alarm_poll_ms = 0;
uint32_t panel_tag = 0;
bool rtc_ok = false;
bool standby_armed = false;  // software standby wakes only after all buttons were released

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
  int8_t fill = f > draw::BATTERY_FILL_MAX ? -1 : (int8_t)f;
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
  if (rtc_ok) {
    rtc_scratch_write(panel_tag);
    rtc_set_minute_alarm(minute_alarm);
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
  if (settings().standby != StandbyStyle::Clock || !rtc_ok || !rtc_read_unix(now) || !rtc_time_valid()) {
    sleep_now(false);  // stray alarm or no time: static screen stays, alarm off
    return;
  }
  int64_t m = now / 60;
  TagBattery tb = tag_battery_now();
  clock_render_standby(display_canvas(), m, tb.low, tb.fill, tb.usb);
  display_present(m % 60 == 0 ? Refresh::Full : Refresh::NoFull);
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
  picker_open = false;
  leave_current();
  screen = Screen::Home;  // where the next button wake lands
  home_sel = 0;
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

// D015 storage: all-white screen, no alarm, power off.
void enter_storage() {
  picker_open = false;
  leave_current();
  screen = Screen::Home;
  home_sel = 0;
  draw::clear(display_canvas());
  display_present(Refresh::Full);
  pending_hint = Refresh::Auto;
  panel_tag = make_tag(PanelKind::White, TagBattery{false, -1, false}, 0);
  sleep_now(false);
}

// ---------- navigation ----------

void go(Screen s) {
  picker_open = false;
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

// Default action (D026): from standby, Home, the menus, and every page when the Action
// button is set to "always default".
void run_action() {
  const Settings& s = settings();
  if (s.default_action == DefaultAction::LifeLoadSlot) life_request_slot(s.action_slot);
  open_mode(mode_for_action(s.default_action));
}

void wake(WakeSource w) {
  phase = Phase::Awake;
  last_input_ms = millis();
  if (rtc_ok) {
    rtc_scratch_write(0);  // panel content unknown if power is lost while awake
    rtc_clear_alarm_flags();
  }
  if (w == WakeSource::Action) run_action();
  else go(Screen::Home);
  dirty = true;
}

// ---------- Settings > Action picker (pop-up list over the Settings menu) ----------
// Choices in order: coin, dice, card, 1 in N, new Life (one each), then Life slot 0 to F.
const DefaultAction PICK_FIXED_ACTIONS[] = {DefaultAction::Coin, DefaultAction::Dice, DefaultAction::Card,
                                            DefaultAction::OneInN, DefaultAction::LifeNewSeed};
constexpr uint8_t PICK_FIXED = sizeof PICK_FIXED_ACTIONS / sizeof PICK_FIXED_ACTIONS[0];  // 5
constexpr uint8_t PICK_COUNT = PICK_FIXED + 16;                                           // 21
uint8_t pick_index(const Settings& s) {
  if (s.default_action == DefaultAction::LifeLoadSlot) return PICK_FIXED + (s.action_slot & 0x0F);
  for (uint8_t i = 0; i < PICK_FIXED; i++) if (PICK_FIXED_ACTIONS[i] == s.default_action) return i;
  return 0;
}

void pick_apply(Settings& s, uint8_t i) {
  if (i < PICK_FIXED) { s.default_action = PICK_FIXED_ACTIONS[i]; s.action_slot = 0; }
  else { s.default_action = DefaultAction::LifeLoadSlot; s.action_slot = i - PICK_FIXED; }
}

void render_picker(GFXcanvas1& c) {
  static char names[PICK_COUNT][24];
  const char* items[PICK_COUNT];
  for (uint8_t i = 0; i < PICK_COUNT; i++) {
    Settings tmp{};
    pick_apply(tmp, i);
    snprintf(names[i], sizeof names[i], "%s", action_name(tmp.default_action, tmp.action_slot));
    items[i] = names[i];
  }
  draw::popup(c, items, PICK_COUNT, picker_sel, pick_index(settings()));
}

// True if the picker took the event. Turn: move; click: choose and close; Back: close
// unchanged. The Action button does nothing here (no surprise action mid-choice).
bool picker_event(Event e) {
  if (!picker_open) return false;
  if (e == Event::TurnCW && picker_sel + 1 < PICK_COUNT) picker_sel++;
  else if (e == Event::TurnCCW && picker_sel > 0) picker_sel--;
  else if (e == Event::Click) { pick_apply(settings(), picker_sel); picker_open = false; }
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
  return screen == Screen::ModePage && (cur_mode == ModeId::Battery || cur_mode == ModeId::Latch);
}

void handle(Event e) {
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
  if (e == Event::Action && screen == Screen::ModePage && settings().action_always && !on_service_page()) {
    run_action();
    return;
  }
  switch (screen) {
    case Screen::Home:
      if (e == Event::TurnCW || e == Event::TurnCCW) { step(home_sel, HOME_GEAR + 1, e); dirty = true; }
      else if (e == Event::Click) {
        if (home_sel == 0) go(Screen::RngMenu);
        else if (home_sel == 1) open_mode(ModeId::Clock);
        else if (home_sel == 2) go(Screen::SimMenu);
        else { set_sel = 0; go(Screen::Settings); }
      } else if (e == Event::Back) enter_standby();  // D006: Back on Home = standby
      else if (e == Event::Action) run_action();
      break;
    case Screen::RngMenu:
      if (e == Event::TurnCW || e == Event::TurnCCW) { step(rng_sel, RNG_MODE_COUNT, e); dirty = true; }
      else if (e == Event::Click) open_mode((ModeId)rng_sel);
      else if (e == Event::Back) go(Screen::Home);
      else if (e == Event::Action) run_action();  // D026
      break;
    case Screen::SimMenu:
      if (e == Event::TurnCW || e == Event::TurnCCW) { step(sim_sel, SIM_COUNT, e); dirty = true; }
      else if (e == Event::Click) {
        if (sim_sel == 0) open_mode(ModeId::Life);
        else { sim_select(sim_sel - 1); open_mode(ModeId::Sim); }
      } else if (e == Event::Back) go(Screen::Home);
      else if (e == Event::Action) run_action();  // D026
      break;
    case Screen::Settings: {
      Settings& s = settings();
      if (picker_event(e)) break;
      if (e == Event::TurnCW || e == Event::TurnCCW) { step(set_sel, SET_COUNT, e); dirty = true; }
      else if (e == Event::Click) {
        if (set_sel == SET_ACTION) { picker_open = true; picker_sel = pick_index(s); }
        else if (set_sel == SET_ACTION_MODE) s.action_always = !s.action_always;
        else if (set_sel == SET_STANDBY)
          s.standby = s.standby == StandbyStyle::Static ? StandbyStyle::Clock : StandbyStyle::Static;
        else if (set_sel == SET_FLIP_ANIM) s.flip_anim = !s.flip_anim;
        else if (set_sel == SET_DIAL) s.dial_reversed = !s.dial_reversed;
        else if (set_sel == SET_LATCH) { open_mode(ModeId::Latch); return; }      // T004/T022
        else if (set_sel == SET_BATTERY) { open_mode(ModeId::Battery); return; }  // T026
        else if (set_sel == SET_DEMOS) { open_mode(ModeId::Demo); return; }      // T025, T028
        else if (set_sel == SET_STORAGE) { enter_storage(); return; }
        dirty = true;  // About just redraws
      } else if (e == Event::Back) go(Screen::Home);  // saves on leave
      else if (e == Event::Action) run_action();  // D026
      break;
    }
    case Screen::ModePage: {
      Mode& md = mode(cur_mode);
      if (md.on_event(e)) { dirty = true; break; }
      if (e == Event::Back)
        go(is_rng_mode(cur_mode) ? Screen::RngMenu : is_settings_mode(cur_mode) ? Screen::Settings
           : is_sim_mode(cur_mode) ? Screen::SimMenu : Screen::Home);
      else if (e == Event::Click || e == Event::Action) { md.generate(); dirty = true; }
      break;
    }
  }
}

void render(GFXcanvas1& c) {
  draw::clear(c);
  switch (screen) {
    case Screen::Home:
      draw::title(c, "RNG box", draw::TITLE_ICON_W);
      draw::menu(c, HOME_ITEMS, 3, home_sel < HOME_GEAR ? home_sel : -1, 70, c.width() - 28);  // the gear sits below these rows
      draw::gear(c, home_sel == HOME_GEAR);
      break;
    case Screen::RngMenu: {
      const char* items[RNG_MODE_COUNT];
      for (uint8_t i = 0; i < RNG_MODE_COUNT; i++) items[i] = mode((ModeId)i).title();
      draw::title(c, "Random Number Generators", draw::TITLE_ICON_W);
      draw::menu(c, items, RNG_MODE_COUNT, rng_sel, 52);
      break;
    }
    case Screen::SimMenu: {
      const char* items[SIM_COUNT];
      items[0] = "Game of Life";
      for (uint8_t i = 1; i < SIM_COUNT; i++) items[i] = anim::title(i - 1);
      draw::title(c, "Simulations", draw::TITLE_ICON_W);
      draw::menu(c, items, SIM_COUNT, sim_sel, 52);
      break;
    }
    case Screen::Settings: {
      const Settings& s = settings();
      static char lines[SET_COUNT][44];
      snprintf(lines[SET_ACTION], 44, "Action: %s", action_name(s.default_action, s.action_slot));
      snprintf(lines[SET_ACTION_MODE], 44, "Action in modes: %s", s.action_always ? "default" : "own");
      snprintf(lines[SET_STANDBY], 44, "Standby: %s", s.standby == StandbyStyle::Clock ? "clock" : "static");
      snprintf(lines[SET_FLIP_ANIM], 44, "RNG flip animations: %s", s.flip_anim ? "on" : "off");
      snprintf(lines[SET_DIAL], 44, "Dial direction: %s", s.dial_reversed ? "reversed" : "normal");
      snprintf(lines[SET_LATCH], 44, "Latch test");
      snprintf(lines[SET_BATTERY], 44, "Battery test");
      snprintf(lines[SET_DEMOS], 44, "Demos");
      snprintf(lines[SET_STORAGE], 44, "Storage: white + off");
      snprintf(lines[SET_ABOUT], 44, "About: v%s", cfg::FW_VERSION);
      const char* items[SET_COUNT];
      for (uint8_t i = 0; i < SET_COUNT; i++) items[i] = lines[i];
      draw::title(c, "Settings", draw::TITLE_ICON_W);
      draw::menu(c, items, SET_COUNT, set_sel, 60);
      if (picker_open) render_picker(c);
      break;
    }
    case Screen::ModePage:
      mode(cur_mode).render(c);
      draw::status(c, power_battery_low());
      return;
  }
  // Menu screens: battery level, top right (D032). The Settings pop-up starts below it.
  BatteryLevel b = power_battery_level();
  draw::battery_icon(c, b.pct, b.usb);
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
}  // namespace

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
  if (w == WakeSource::Alarm) {
    minute_tick();
    return;  // still powered: standby phase continues in ui_loop
  }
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
static Event serial_debug() {
  while (Serial.available()) {
    char ch = Serial.read();
    switch (ch) {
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
  uint32_t timeout = screen == Screen::ModePage ? mode(cur_mode).idle_timeout_ms() : cfg::IDLE_STANDBY_MS;
  if (millis() - last_input_ms >= timeout) enter_standby();
}
