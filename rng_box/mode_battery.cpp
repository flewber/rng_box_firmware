// Battery test (T026): logs the pack's charge and discharge curves for the voltage-to-%
// table (T011). Settings > Battery test. While this page is open it samples once a minute
// to LittleFS, whatever the state:
//   Charging    VSYS at or above 4.30 V: USB powers the box (the pack tops out at 4.2 V).
//   Discharging otherwise: the box runs on the pack. With the power sink fitted it runs
//               under a fixed load (sink on, both cores busy, onboard LED on). With the
//               RTC fitted (or nothing) there is no extra load: the box's own draw.
// Vbat: a 100k/100k divider from the pack + to GP27 (Pico pin 32), so the pack can be read
// on USB too (VSYS is then the USB voltage). Vbat = 2 x the pin voltage.
// Expansion slot (the RTC header): RTC = answers on I2C. Power sink = no answer, and its
// 10k pull-down holds GP14 low against the internal pull-up (~50k); GP14 then drives the
// sink's transistor. Empty = no answer, GP14 reads high. GP14 is driven only for a sink
// that was positively seen, so it never fights the I2C bus. With the sink fitted there is
// no clock: times are seconds since boot (tools/battery_log.py handles the jumps), and
// the box opens this page at boot so a brownout does not end the run.
// Discharging below 3.00 V for three samples in a row switches the load off (Empty);
// it comes back after the next charge.
// Charge: ~% from the T026 curve (power.h, D032): 0% = where the box died on its idle
// draw after the cutoff, not the cutoff itself.
// Over USB serial, "B" dumps the log as CSV (tools/battery_log.py). Nothing else is ever
// sent anywhere.
#include <LittleFS.h>
#include "draw.h"
#include "modes.h"
#include "power.h"
#include "rtc.h"

volatile bool g_battery_burn = false;  // read by loop1() on core 1 (rng_box.ino)

namespace {
constexpr const char* LOG_PATH = "/bat_log2.bin";  // 0.6.1 format (bat_log.bin: 0.5.x steps)
constexpr uint16_t CHARGE_MV = 4300;   // VSYS at or above: on USB
constexpr uint16_t CUTOFF_MV = 3000;   // stop the load well before the pack's own protection
constexpr uint8_t CUTOFF_SAMPLES = 3;  // in a row, so one dip does not end the run
constexpr uint32_t SAMPLE_MS = 60000;
constexpr uint32_t CHECK_MS = 1000;    // state check (plug in, unplug)
constexpr uint32_t CONFIRM_MS = 10000; // second Hold within this deletes the log
constexpr int PIN_VBAT_ADC = 27;
constexpr float VBAT_SCALE = 2.0f;     // 100k/100k divider
constexpr int PIN_SINK = cfg::PIN_RTC_SDA;  // GP14 on the carrier

enum class Slot : uint8_t { Empty = 0, Rtc = 1, Sink = 2 };
const char* const SLOT_NAME[] = {"empty", "RTC", "Power Sink"};
Slot g_slot = Slot::Empty;
bool g_slot_known = false;

enum State : uint8_t { DISCHARGING = 1, CHARGING = 2 };

enum Flag : uint8_t {
  F_VBUS = 1, F_LOAD = 2, F_STATE_CHANGE = 4, F_OPEN = 32, F_CUTOFF = 64,
};

struct Rec {  // 16 bytes
  uint32_t t;        // RTC unix seconds (UTC), or seconds since boot with no RTC
  uint16_t vsys_mv, vbat_mv, spare;
  int16_t temp_c10;
  uint8_t state;     // bits 0-1: State; bits 6-7: Slot
  uint8_t flags;
  uint16_t up_min;   // minutes since this boot: shows restarts and brownouts
};
static_assert(sizeof(Rec) == 16, "log record size");

bool fs() {
  static bool tried = false, ok = false;
  if (!tried) { tried = true; ok = LittleFS.begin(); }
  return ok;
}

uint16_t adc_mv(int pin, float scale) {
  analogReadResolution(12);
  analogRead(pin);  // first read after a channel switch can be off (high source impedance)
  delayMicroseconds(50);
  uint32_t sum = 0;
  for (int i = 0; i < 64; i++) sum += analogRead(pin);
  return (uint16_t)lroundf(sum / 64.0f * 3300.0f / 4095.0f * scale);
}

Slot detect_slot() {
  if (g_slot_known) return g_slot;  // the slot cannot change without a power cycle
  g_slot_known = true;
  int64_t t;
  if (rtc_read_unix(t)) {
    g_slot = Slot::Rtc;
  } else {
    pinMode(PIN_SINK, INPUT_PULLUP);
    delay(2);
    if (digitalRead(PIN_SINK) == LOW) {
      pinMode(PIN_SINK, OUTPUT);
      digitalWrite(PIN_SINK, LOW);
      g_slot = Slot::Sink;
    } else {
      pinMode(PIN_SINK, INPUT);
      g_slot = Slot::Empty;
    }
  }
  Serial.printf("[bat] expansion slot: %s\n", SLOT_NAME[(int)g_slot]);
  return g_slot;
}

uint32_t now_unix() {
  int64_t t;
  if (g_slot == Slot::Rtc && rtc_read_unix(t) && t > 0) return (uint32_t)t;
  return millis() / 1000;
}

class BatteryMode : public Mode {
 public:
  const char* title() const override { return "Battery test"; }

  void enter() override {
    detect_slot();
    pinMode(PIN_LED, OUTPUT);
    if (fs()) LittleFS.remove("/bat_state.bin");  // 0.5.x step state, no longer used
    log_count_ = log_records();
    low_count_ = 0;
    cut_ = false;
    confirm_ = false;
    have_state_ = false;
    open_flag_ = F_OPEN;
    last_check_ = millis() - CHECK_MS;
    last_sample_ = millis() - SAMPLE_MS;  // sample at once
    full_next_ = true;
  }

  void leave() override {
    set_load(false);
    Serial.println("[bat] page left: logging stopped");
  }

  bool on_event(Event e) override {
    if (e == Event::Hold) {  // Hold twice: delete the log
      if (confirm_ && millis() - confirm_at_ < CONFIRM_MS) {
        if (fs()) LittleFS.remove(LOG_PATH);
        log_count_ = 0;
        confirm_ = false;
        Serial.println("[bat] log deleted");
      } else {
        confirm_ = true;
        confirm_at_ = millis();
      }
      full_next_ = true;
      return true;
    }
    if (set_page_) return settings_event(e);
    // D104: a turn shows the gear (8 s); a click on it opens Battery settings. Nothing else
    // here takes input, so stray input cannot change the test.
    if (e == Event::TurnCW || e == Event::TurnCCW) { gear_until_ = millis() + 8000; if (!gear_until_) gear_until_ = 1; return true; }
    if (e == Event::Click && gear_until_) { set_page_ = true; row_ = 0; pop_ = false; gear_until_ = 0; return true; }
    if (e == Event::Click || e == Event::Action) return true;
    return false;  // Back leaves (logging stops)
  }

  void generate() override {}

  bool tick(uint32_t) override {
    uint32_t now = millis();
    bool redraw = false;
    if (confirm_ && now - confirm_at_ >= CONFIRM_MS) { confirm_ = false; redraw = true; }
    if (gear_until_ && (int32_t)(now - gear_until_) >= 0) { gear_until_ = 0; redraw = true; }
    if (now - last_check_ < CHECK_MS) return redraw;
    last_check_ = now;
    vsys_ = adc_mv(cfg::PIN_VSYS_ADC, 3.0f);
    vbat_ = adc_mv(PIN_VBAT_ADC, VBAT_SCALE);
    // Whether this reading was taken under load. set_load() below may switch the sink on
    // after the read; until 0.9.67 that first reading was flagged loaded and then corrected
    // for a sag it never had (the page showed ~100% at ~82%, 2026-12-24).
    read_loaded_ = g_battery_burn;
    State s = vsys_ >= CHARGE_MV ? CHARGING : DISCHARGING;
    uint8_t flags = open_flag_;
    bool due = now - last_sample_ >= SAMPLE_MS;
    if (!have_state_ || s != state_) {
      if (have_state_) flags |= F_STATE_CHANGE;
      state_ = s;
      have_state_ = true;
      state_since_ = now;
      low_count_ = 0;
      if (s == CHARGING) cut_ = false;
      due = true;
      redraw = true;
    }
    set_load(state_ == DISCHARGING && !cut_ && g_slot == Slot::Sink);
    if (due) {
      if (state_ == DISCHARGING && !cut_) {
        low_count_ = vsys_ < CUTOFF_MV ? low_count_ + 1 : 0;
        if (low_count_ >= CUTOFF_SAMPLES) {
          cut_ = true;
          set_load(false);
          flags |= F_CUTOFF;
        }
      }
      last_sample_ = now;
      sample(flags);
      open_flag_ = 0;
      redraw = true;  // one refresh a minute; while discharging it is part of the load
    }
    return redraw;
  }

  void render(GFXcanvas1& c) override {
    if (set_page_) { render_settings(c); return; }
    render_test(c);
    if (gear_until_) draw::gear(c, true);
  }

  // ---- D104: Battery settings (thresholds on VSYS, 0.01 V steps, lists loop both ways) ----
  bool set_page_ = false, pop_ = false;
  uint8_t row_ = 0;
  int pop_sel_ = 0;
  uint32_t gear_until_ = 0;
  static int pop_n(uint8_t r) { return r == 0 ? BAT_EMPTY_MAX - BAT_EMPTY_MIN + 1 : BAT_WARN_MAX - BAT_WARN_MIN + 1; }
  static uint16_t row_mv(uint8_t r, int i) {
    return r == 0 ? bat_empty_mv((int8_t)(BAT_EMPTY_MIN + i)) : bat_warn_mv((int8_t)(BAT_WARN_MIN + i));
  }
  static int cur_index(uint8_t r) {
    return r == 0 ? settings().bat_empty_code - BAT_EMPTY_MIN : settings().bat_warn_code - BAT_WARN_MIN;
  }
  bool settings_event(Event e) {
    if (pop_) {
      const int n = pop_n(row_);
      if (e == Event::TurnCW) pop_sel_ = (pop_sel_ + 1) % n;
      else if (e == Event::TurnCCW) pop_sel_ = (pop_sel_ + n - 1) % n;
      else if (e == Event::Click) {
        if (row_ == 0) settings().bat_empty_code = (int8_t)(BAT_EMPTY_MIN + pop_sel_);
        else settings().bat_warn_code = (int8_t)(BAT_WARN_MIN + pop_sel_);
        pop_ = false;
      } else if (e == Event::Back) pop_ = false;
      return true;
    }
    if (e == Event::TurnCW) row_ = 1;
    else if (e == Event::TurnCCW) row_ = 0;
    else if (e == Event::Click) { pop_ = true; pop_sel_ = cur_index(row_); }
    else if (e == Event::Back) { set_page_ = false; settings_save(); full_next_ = true; }
    return true;  // Action does nothing here
  }
  void render_settings(GFXcanvas1& c) {
    static char rows[2][40];
    snprintf(rows[0], 40, "Battery empty: %u.%02u V", power_empty_mv() / 1000, power_empty_mv() % 1000 / 10);
    snprintf(rows[1], 40, "Low battery warning: %u.%02u V", power_warn_mv() / 1000, power_warn_mv() % 1000 / 10);
    const char* items[2] = {rows[0], rows[1]};
    draw::menu_page(c, "Battery settings", items, 2, row_, "Defaults 3.30 V and 3.55 V (VSYS)");
    if (!pop_) return;
    static char names[61][10];
    const char* list[61];
    const int n = pop_n(row_);
    for (int i = 0; i < n; i++) {
      const uint16_t mv = row_mv(row_, i);
      snprintf(names[i], 10, "%u.%02u V", mv / 1000, mv % 1000 / 10);
      list[i] = names[i];
    }
    draw::popup(c, list, n, pop_sel_, cur_index(row_));
  }

  void render_test(GFXcanvas1& c) {
    char b[48];
    c.setTextWrap(false);
    draw::title(c, "Battery test", draw::TITLE_ICON_W);
    BatteryLevel lvl = power_battery_level();  // the same icon as the menus (D032)
    draw::battery_icon(c, lvl.pct, lvl.usb, lvl.full, power_battery_low());
    int y = 76;
    auto line = [&](const char* s) { draw::text_at(c, s, 14, y, draw::FONT_MED); y += 38; };
    snprintf(b, sizeof b, "Vsys: %.3fV", vsys_ / 1000.0f);
    line(b);
    // No Vbat line since 0.9.67: the GP27 divider was removed (T037), so GP27 floats (~1.47 V).
    // The log keeps the column; the % below uses Vbat only if a divider reads.
    // Charge estimate (T011, D032). Under the power sink the pack sags by about 0.1 V
    // (T026: Vbat 94 to 125 mV, VSYS 132 to 160 mV), so add that back before the lookup.
    bool load = read_loaded_;
    int pct = power_pct_from_mv(vbat_ + (load ? SINK_SAG_VBAT_MV : 0), vsys_ + (load ? SINK_SAG_VSYS_MV : 0),
                                state_ == CHARGING);
    if (pct < 0) snprintf(b, sizeof b, "Charge: unknown");
    else snprintf(b, sizeof b, "Charge: ~%d%%", pct);
    line(b);
    line(state_ == CHARGING ? "State: Charging" : cut_ ? "State: Empty" : "State: Discharging");
    snprintf(b, sizeof b, "Expansion slot: %s", SLOT_NAME[(int)g_slot]);
    draw::text_at(c, b, 14, y, draw::FONT_SMALL);
    y += 32;
    uint32_t el = (millis() - state_since_) / 60000;
    if (confirm_) snprintf(b, sizeof b, "Hold again: delete log");
    else snprintf(b, sizeof b, "Log %lu, %lu:%02lu h, load %s", (unsigned long)log_count_,
                  (unsigned long)(el / 60), (unsigned long)(el % 60), g_battery_burn ? "on" : "off");
    draw::text_at(c, b, 14, y, draw::FONT_SMALL);
    y += 32;
    if (pct >= 0 && state_ == CHARGING) draw::text_at(c, "Charge is rough while charging", 14, y, draw::FONT_SMALL);
    else if (pct >= 0 && load) draw::text_at(c, "Charge corrected for the sink", 14, y, draw::FONT_SMALL);
  }

  Refresh refresh_hint() override {
    Refresh r = full_next_ ? Refresh::Full : Refresh::Auto;
    full_next_ = false;
    return r;
  }

  uint32_t idle_timeout_ms() const override { return UINT32_MAX; }  // logs until Back

  void dump(Print& out) {
    if (!fs()) { out.println("BATLOG 0\nEND"); return; }
    File f = LittleFS.open(LOG_PATH, "r");
    uint32_t n = f ? f.size() / sizeof(Rec) : 0;
    out.printf("BATLOG %lu\n", (unsigned long)n);
    out.println("unix,state,vsys_mv,vbat_mv,temp_c,vbus,load,flags,up_min,slot");
    Rec r;
    while (f && f.read((uint8_t*)&r, sizeof r) == sizeof r)
      out.printf("%lu,%s,%u,%u,%.1f,%u,%u,%u,%u,%s\n", (unsigned long)r.t,
                 (r.state & 3) == CHARGING ? "charging" : "discharging", r.vsys_mv, r.vbat_mv,
                 r.temp_c10 / 10.0f, r.flags & F_VBUS ? 1 : 0, r.flags & F_LOAD ? 1 : 0, r.flags,
                 r.up_min, SLOT_NAME[(r.state >> 6) % 3]);
    if (f) f.close();
    out.println("END");
  }

 private:
  void set_load(bool on) {
    if (on == g_battery_burn) return;
    g_battery_burn = on;
    digitalWrite(PIN_LED, on ? HIGH : LOW);
    if (g_slot == Slot::Sink) digitalWrite(PIN_SINK, on ? HIGH : LOW);
    power_set_sink_load(on && g_slot == Slot::Sink);
    Serial.printf("[bat] load %s%s\n", on ? "on" : "off", g_slot == Slot::Sink ? " (with power sink)" : "");
  }

  void sample(uint8_t flags) {
    Rec r{};
    r.t = now_unix();
    r.vsys_mv = vsys_;
    r.vbat_mv = vbat_;
    r.temp_c10 = (int16_t)lroundf(analogReadTemp() * 10.0f);
    r.state = state_ | (uint8_t)g_slot << 6;
    r.flags = flags | (power_usb_present() ? F_VBUS : 0) | (read_loaded_ ? F_LOAD : 0);  // load during the reading
    r.up_min = (uint16_t)(millis() / 60000);
    if (fs()) {
      File f = LittleFS.open(LOG_PATH, "a");
      if (f) { f.write((const uint8_t*)&r, sizeof r); f.close(); log_count_++; }
    }
    Serial.printf("[bat] %lu %s vsys %u mV vbat %u mV temp %.1f flags 0x%02X\n", (unsigned long)r.t,
                  state_ == CHARGING ? "charging" : "discharging", r.vsys_mv, r.vbat_mv,
                  r.temp_c10 / 10.0f, r.flags);
  }

  uint32_t log_records() {
    if (!fs()) return 0;
    File f = LittleFS.open(LOG_PATH, "r");
    uint32_t n = f ? f.size() / sizeof(Rec) : 0;
    if (f) f.close();
    return n;
  }

  State state_ = DISCHARGING;
  uint8_t low_count_ = 0, open_flag_ = F_OPEN;
  bool have_state_ = false, cut_ = false, confirm_ = false, full_next_ = true;
  uint16_t vsys_ = 0, vbat_ = 0;
  bool read_loaded_ = false;
  uint32_t last_check_ = 0, last_sample_ = 0, state_since_ = 0, confirm_at_ = 0, log_count_ = 0;
};

BatteryMode g_mode;
}  // namespace

Mode& battery_mode() { return g_mode; }
// At boot: the power sink is fitted, so this is a test rig: open the logger.
bool battery_resume_at_boot() { return detect_slot() == Slot::Sink; }
void battery_dump(Print& out) { g_mode.dump(out); }

// Core 1 load while discharging. Integer and float work that the compiler cannot drop;
// idles with delay() otherwise.
void battery_burn_loop1() {
  if (!g_battery_burn) { delay(50); return; }
  static volatile float acc = 1.0f;
  static volatile uint32_t h = 2166136261u;
  for (int i = 0; i < 20000; i++) {
    h = (h ^ i) * 16777619u;
    acc = acc * 1.0000001f + (float)(h & 0xFF) * 1e-6f;
  }
}

// Bench check over USB serial ("L"): toggles the power sink, only if one was detected.
void battery_ext_toggle() {
  if (detect_slot() != Slot::Sink) { Serial.println("[bat] L: no power sink in the expansion slot"); return; }
  bool on = !digitalRead(PIN_SINK);
  digitalWrite(PIN_SINK, on);
  Serial.printf("[bat] L: power sink %s, VSYS %u mV\n", on ? "ON" : "off", adc_mv(cfg::PIN_VSYS_ADC, 3.0f));
}
