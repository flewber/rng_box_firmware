// Battery test (T026): a calibration run for the voltage-to-% table (T011).
// Settings > Battery test. Three steps, each logged once a minute to LittleFS:
//   1. Discharge on battery under a high load (both cores busy, onboard LED on) until VSYS
//      stays below the cutoff (3.00 V) or the board browns out.
//   2. Charge on USB with no extra load. Alec presses Generate when the SHIM's charge LED
//      goes out (the firmware cannot see the battery while USB powers VSYS).
//   3. Unplug USB: discharge again from full under the same load until the cutoff.
// Extra load (optional): with the RTC module unplugged, GP14 (its SDA pin) drives a
// transistor and resistors on the RTC header's 3V3 and GND, high while discharging. Used
// only when no RTC answers and GP14 reads low against the internal pull-up (the board's
// 10k pull-down), so it never fights the I2C bus; times are then seconds since boot. Base or gate needs a 10k pull-down so the load is off while the Pico is not driving.
// Each record also holds GP27 and GP28 (SHIM pin 34) to check whether either follows the
// battery (Q8), VBUS, and the chip temperature. For run 1, GP27 has a 100k/100k divider
// from the pack, so it reads half the battery voltage even on USB. The test state is in
// flash too, so a brownout or a reboot picks it up again: the box opens this page at boot
// when no RTC answers (load board fitted); with the RTC fitted it waits for this page.
// Over USB serial, "B" dumps the log as CSV (tools/battery_log.py). Nothing else is ever
// sent anywhere.
#include <LittleFS.h>
#include "draw.h"
#include "modes.h"
#include "power.h"
#include "rtc.h"

volatile bool g_battery_burn = false;  // read by loop1() on core 1 (rng_box.ino)

namespace {
constexpr const char* STATE_PATH = "/bat_state.bin";
constexpr const char* LOG_PATH = "/bat_log.bin";
constexpr uint32_t STATE_MAGIC = 0xBA77E501;
constexpr uint16_t CUTOFF_MV = 3000;   // stop well before the pack's own protection
constexpr uint8_t CUTOFF_SAMPLES = 3;  // in a row, so one dip does not end the run
constexpr uint32_t SAMPLE_MS = 60000;
constexpr uint32_t RTC_EPOCH_MIN = 1000000000u;  // below this a time is seconds since boot
constexpr uint32_t CHARGE_REDRAW_MS = 10UL * 60000;  // screen updates while charging
// PIN_LED (GP25, the Pico 2 onboard LED, from the core): part of the load, and a sign it runs.
constexpr int PIN_GP27 = 27, PIN_GP28 = 28;
constexpr int PIN_EXT_LOAD = cfg::PIN_RTC_SDA;  // GP14 on the carrier
bool g_ext = false;  // RTC missing: GP14 drives the extra load, time = uptime

enum class Phase : uint8_t { Idle = 0, Discharge1 = 1, Charge = 2, Discharge2 = 3, Done = 4 };
const char* const PHASE_NAME[] = {"idle", "discharge 1", "charge", "discharge 2", "done"};

enum Flag : uint8_t {
  F_VBUS = 1, F_LOAD = 2, F_PHASE_START = 4, F_MARK_FULL = 8, F_TEST_START = 16, F_BOOT = 32,
  F_CUTOFF = 64, F_STOP = 128,
};

struct State {
  uint32_t magic;
  uint8_t phase, marked_full;
  uint16_t cutoff_mv;
  uint32_t test_start, phase_start;  // unix seconds (RTC, UTC)
  uint32_t reserved[2];
};

struct Rec {  // 16 bytes
  uint32_t t;
  uint16_t vsys_mv, gp28_mv, gp27_mv;
  int16_t temp_c10;
  uint8_t phase, flags;
  uint16_t up_min;  // minutes since this boot: shows restarts and brownouts
};
static_assert(sizeof(Rec) == 16, "log record size");

bool fs() {
  static bool tried = false, ok = false;
  if (!tried) { tried = true; ok = LittleFS.begin(); }
  return ok;
}

uint16_t adc_mv(int pin, float scale) {
  analogReadResolution(12);
  uint32_t sum = 0;
  for (int i = 0; i < 64; i++) sum += analogRead(pin);
  return (uint16_t)lroundf(sum / 64.0f * 3300.0f / 4095.0f * scale);
}

uint32_t now_unix() {
  int64_t t;
  if (!g_ext && rtc_read_unix(t) && t > 0) return (uint32_t)t;
  return millis() / 1000;  // no RTC: uptime (the dump marks it with up_min)
}

class BatteryMode : public Mode {
 public:
  const char* title() const override { return "Battery test"; }

  bool load_state() {
    if (!fs()) return false;
    File f = LittleFS.open(STATE_PATH, "r");
    State s{};
    bool ok = f && f.read((uint8_t*)&s, sizeof s) == sizeof s && s.magic == STATE_MAGIC;
    if (f) f.close();
    st_ = ok ? s : State{STATE_MAGIC, 0, 0, CUTOFF_MV, 0, 0, {0, 0}};
    return ok;
  }

  bool active() { load_state(); return st_.phase >= 1 && st_.phase <= 3; }

  void enter() override {
    load_state();
    sel_ = 0;
    low_count_ = 0;
    first_sample_ = true;
    last_sample_ = millis() - SAMPLE_MS;  // sample at once
    last_draw_ = 0;
    log_count_ = log_records();
    pinMode(PIN_LED, OUTPUT);
    if (!g_ext) {
      int64_t t;
      // Which board is in the RTC header? RTC: answers on I2C. Load board: no answer, and
      // its 10k pull-down holds GP14 low against the internal pull-up (~50k). Nothing
      // fitted: no answer, GP14 reads high. Drive GP14 only for a positively seen load board.
      if (!rtc_read_unix(t)) {
        pinMode(PIN_EXT_LOAD, INPUT_PULLUP);
        delay(2);
        g_ext = digitalRead(PIN_EXT_LOAD) == LOW;
        if (!g_ext) Serial.println("[bat] no RTC and no load board (GP14 reads high)");
      }
      if (g_ext) {
        pinMode(PIN_EXT_LOAD, OUTPUT);
        digitalWrite(PIN_EXT_LOAD, LOW);
        Serial.println("[bat] no RTC: GP14 drives the extra load, times are seconds since boot");
      }
    }
    // The clock changed since the step started (RTC swapped for the load board or back):
    // restart the step's clock so the elapsed time on screen stays sensible.
    uint32_t now = now_unix();
    if (active() && (st_.phase_start >= RTC_EPOCH_MIN) != (now >= RTC_EPOCH_MIN)) {
      st_.phase_start = now;
      save_state();
      Serial.println("[bat] clock source changed: step time restarts");
    }
    full_next_ = true;
  }

  void leave() override {
    set_load(false);
    if (phase() != Phase::Idle && phase() != Phase::Done) Serial.println("[bat] page left: test paused");
  }

  bool on_event(Event e) override {
    if (e == Event::TurnCW || e == Event::TurnCCW) {
      uint8_t n = phase() == Phase::Idle ? 2 : 1;  // idle: Start, Delete log; running: Stop
      if (phase() == Phase::Idle) sel_ = e == Event::TurnCW ? 1 : 0;
      else sel_ = e == Event::TurnCW ? n : 0;
      return true;
    }
    if (e == Event::Click || e == Event::Generate) { act(); return true; }
    return false;  // Back leaves (the test pauses and resumes on the next visit or boot)
  }

  void generate() override { act(); }

  bool tick(uint32_t) override {
    // millis(), not the loop's time stamp: an event handled in this loop may have just set
    // last_sample_ later than that stamp.
    uint32_t now = millis();
    bool usb = power_usb_present();
    bool redraw = usb != last_usb_;
    last_usb_ = usb;
    Phase p = phase();
    // Phase changes that follow from USB.
    if (p == Phase::Charge && st_.marked_full && !usb) {
      set_phase(Phase::Discharge2);
      p = phase();
      redraw = true;
    }
    bool discharging = p == Phase::Discharge1 || p == Phase::Discharge2;
    set_load(discharging && !usb);

    if (p != Phase::Idle && p != Phase::Done && now - last_sample_ >= SAMPLE_MS) {
      last_sample_ = now;
      sample(0);
      if (discharging && !usb) {
        low_count_ = last_.vsys_mv < st_.cutoff_mv ? low_count_ + 1 : 0;
        if (low_count_ >= CUTOFF_SAMPLES) {
          set_load(false);
          sample(F_CUTOFF);
          set_phase(p == Phase::Discharge1 ? Phase::Charge : Phase::Done);
          low_count_ = 0;
        }
      }
      // Discharge: show every sample (the refresh is part of the load). Charge: every 10 min.
      if (discharging || now - last_draw_ >= CHARGE_REDRAW_MS) redraw = true;
    }
    if (p == Phase::Idle && now - last_draw_ >= SAMPLE_MS) {  // idle page: live voltage
      last_.vsys_mv = adc_mv(cfg::PIN_VSYS_ADC, 3.0f);
      last_.gp28_mv = adc_mv(PIN_GP28, 1.0f);
      last_.gp27_mv = adc_mv(PIN_GP27, 1.0f);
      redraw = true;
    }
    if (redraw) last_draw_ = now;
    return redraw;
  }

  void render(GFXcanvas1& c) override {
    char b[48];
    Phase p = phase();
    bool usb = power_usb_present();
    c.setTextWrap(false);
    draw::title(c, "Battery test");
    int y = 64;  // about 24 characters per line in FONT_SMALL
    auto line = [&](const char* s) { draw::text_at(c, s, 14, y, draw::FONT_SMALL); y += 26; };
    if (p == Phase::Idle) {
      snprintf(b, sizeof b, "Battery %.3f V%s", last_.vsys_mv / 1000.0f, usb ? " (USB)" : "");
      line(b);
      snprintf(b, sizeof b, "GP28 %.3f  GP27 %.3f", last_.gp28_mv / 1000.0f, last_.gp27_mv / 1000.0f);
      line(b);
      line("1 Empty it under load");
      line("2 Charge to full on USB");
      line("3 Empty it again");
      snprintf(b, sizeof b, "Log: %lu, %s", (unsigned long)log_count_, g_ext ? "GP14 load" : "no extra load");
      line(b);
      draw::button(c, "Start", 14, 240, 150, 44, sel_ == 0);
      draw::button(c, "Delete log", 180, 240, 150, 44, sel_ == 1);
      return;
    }
    static const char* const STEP[] = {"", "1/3: discharge", "2/3: charge", "3/3: discharge", "3/3: done"};
    uint32_t t = now_unix(), el = t > st_.phase_start ? t - st_.phase_start : 0;  // uptime clock restarts at boot
    snprintf(b, sizeof b, "Step %s", STEP[(int)p]);
    line(b);
    snprintf(b, sizeof b, "VSYS %.3f V, %lu:%02lu h", last_.vsys_mv / 1000.0f, (unsigned long)(el / 3600),
             (unsigned long)(el / 60 % 60));
    line(b);
    snprintf(b, sizeof b, "GP28 %.3f  GP27 %.3f", last_.gp28_mv / 1000.0f, last_.gp27_mv / 1000.0f);
    line(b);
    snprintf(b, sizeof b, "%lu samples, chip %.0f C", (unsigned long)log_count_, last_.temp_c10 / 10.0f);
    line(b);
    switch (p) {
      case Phase::Discharge1:
      case Phase::Discharge2:
        if (usb) {
          line("USB in: paused.");
          line("Unplug to go on, or");
          line("press if it is empty.");
        } else {
          snprintf(b, sizeof b, "High load to %.2f V", st_.cutoff_mv / 1000.0f);
          line(b);
          line(g_ext ? "(LED on, GP14 load on)" : "(Pico LED on)");
        }
        break;
      case Phase::Charge:
        if (st_.marked_full) line("Full. Unplug for step 3.");
        else if (!usb) {
          line("Empty. Plug in USB.");
          line("Or SHIM off till then.");
        } else {
          line("Charging. Press when");
          line("the SHIM LED is off.");
        }
        break;
      case Phase::Done:
        line("Done. SHIM off, then");
        line("charge. Press to close.");
        break;
      default: break;
    }
    if (p != Phase::Done) draw::button(c, "Stop test", 230, 250, 150, 40, sel_ == 1);
  }

  Refresh refresh_hint() override {
    Refresh r = full_next_ ? Refresh::Full : Refresh::Auto;
    full_next_ = false;
    return r;
  }

  uint32_t idle_timeout_ms() const override {
    return (st_.phase >= 1 && st_.phase <= 3) ? UINT32_MAX : cfg::IDLE_STANDBY_MS;
  }

  void dump(Print& out) {
    if (!fs()) { out.println("BATLOG 0\nEND"); return; }
    File f = LittleFS.open(LOG_PATH, "r");
    uint32_t n = f ? f.size() / sizeof(Rec) : 0;
    out.printf("BATLOG %lu\n", (unsigned long)n);
    out.println("unix,phase,vsys_mv,gp28_mv,gp27_mv,temp_c,vbus,load,flags,up_min,ext");
    Rec r;
    while (f && f.read((uint8_t*)&r, sizeof r) == sizeof r)
      out.printf("%lu,%u,%u,%u,%u,%.1f,%u,%u,%u,%u,%u\n", (unsigned long)r.t, r.phase & 0x7F, r.vsys_mv, r.gp28_mv,
                 r.gp27_mv, r.temp_c10 / 10.0f, r.flags & F_VBUS ? 1 : 0, r.flags & F_LOAD ? 1 : 0,
                 r.flags, r.up_min, r.phase >> 7);
    if (f) f.close();
    out.println("END");
  }

 private:
  Phase phase() const { return (Phase)st_.phase; }

  void act() {
    Phase p = phase();
    bool usb = power_usb_present();
    if (p == Phase::Idle) {
      if (sel_ == 1) {
        if (fs()) LittleFS.remove(LOG_PATH);
        log_count_ = 0;
        Serial.println("[bat] log deleted");
        sel_ = 0;
        return;
      }
      st_ = State{STATE_MAGIC, 0, 0, CUTOFF_MV, now_unix(), 0, {0, 0}};
      set_phase(Phase::Discharge1, F_TEST_START);
      return;
    }
    if (sel_ == 1 && p != Phase::Done) {  // Stop test (log kept)
      set_load(false);
      sample(F_STOP);
      set_phase(Phase::Idle);
      sel_ = 0;
      return;
    }
    switch (p) {
      case Phase::Discharge1:
      case Phase::Discharge2:
        if (usb) {  // brownout or protection cut it off before the cutoff: Alec says it is empty
          sample(F_CUTOFF);
          set_phase(p == Phase::Discharge1 ? Phase::Charge : Phase::Done);
        }
        break;
      case Phase::Charge:
        if (!st_.marked_full) {
          st_.marked_full = 1;
          sample(F_MARK_FULL);
          save_state();
        }
        break;
      case Phase::Done:
        set_phase(Phase::Idle);
        break;
      default: break;
    }
  }

  void set_phase(Phase p, uint8_t extra = 0) {
    st_.phase = (uint8_t)p;
    st_.phase_start = now_unix();
    if (p != Phase::Charge) st_.marked_full = 0;
    save_state();
    low_count_ = 0;
    Serial.printf("[bat] phase -> %s\n", PHASE_NAME[(int)p]);
    if (p != Phase::Idle && p != Phase::Done) {
      set_load((p == Phase::Discharge1 || p == Phase::Discharge2) && !power_usb_present());
      sample(F_PHASE_START | extra);
      last_sample_ = millis();
    }
    full_next_ = true;
  }

  void save_state() {
    if (!fs()) return;
    if (st_.phase == (uint8_t)Phase::Idle) { LittleFS.remove(STATE_PATH); return; }
    File f = LittleFS.open(STATE_PATH, "w");
    if (f) { f.write((const uint8_t*)&st_, sizeof st_); f.close(); }
  }

  void set_load(bool on) {
    if (on == g_battery_burn) return;
    g_battery_burn = on;
    digitalWrite(PIN_LED, on ? HIGH : LOW);
    if (g_ext) digitalWrite(PIN_EXT_LOAD, on ? HIGH : LOW);
    Serial.printf("[bat] load %s%s\n", on ? "on" : "off", g_ext ? " (with GP14 extra load)" : "");
  }

  void sample(uint8_t flags) {
    Rec r{};
    r.t = now_unix();
    r.vsys_mv = adc_mv(cfg::PIN_VSYS_ADC, 3.0f);
    r.gp28_mv = adc_mv(PIN_GP28, 1.0f);
    r.gp27_mv = adc_mv(PIN_GP27, 1.0f);
    r.temp_c10 = (int16_t)lroundf(analogReadTemp() * 10.0f);
    r.phase = st_.phase | (g_ext ? 0x80 : 0);  // bit 7: extra load fitted, uptime clock
    r.flags = flags | (power_usb_present() ? F_VBUS : 0) | (g_battery_burn ? F_LOAD : 0) | (first_sample_ ? F_BOOT : 0);
    r.up_min = (uint16_t)(millis() / 60000);
    first_sample_ = false;
    last_ = r;
    if (fs()) {
      File f = LittleFS.open(LOG_PATH, "a");
      if (f) { f.write((const uint8_t*)&r, sizeof r); f.close(); log_count_++; }
    }
    Serial.printf("[bat] %lu %s vsys %u mV gp28 %u gp27 %u temp %.1f flags 0x%02X\n", (unsigned long)r.t,
                  PHASE_NAME[r.phase & 0x7F], r.vsys_mv, r.gp28_mv, r.gp27_mv, r.temp_c10 / 10.0f, r.flags);
  }

  uint32_t log_records() {
    if (!fs()) return 0;
    File f = LittleFS.open(LOG_PATH, "r");
    uint32_t n = f ? f.size() / sizeof(Rec) : 0;
    if (f) f.close();
    return n;
  }

  State st_{};
  Rec last_{};
  uint8_t sel_ = 0, low_count_ = 0;
  bool first_sample_ = true, full_next_ = true, last_usb_ = false;
  uint32_t last_sample_ = 0, last_draw_ = 0, log_count_ = 0;
};

BatteryMode g_mode;
}  // namespace

Mode& battery_mode() { return g_mode; }
bool battery_test_active() { return g_mode.active(); }
void battery_dump(Print& out) { g_mode.dump(out); }

// Core 1 load for the discharge steps. Integer and float work that the compiler cannot
// drop; idles with delay() when the test is not discharging.
void battery_burn_loop1() {
  if (!g_battery_burn) { delay(50); return; }
  static volatile float acc = 1.0f;
  static volatile uint32_t h = 2166136261u;
  for (int i = 0; i < 20000; i++) {
    h = (h ^ i) * 16777619u;
    acc = acc * 1.0000001f + (float)(h & 0xFF) * 1e-6f;
  }
}

// Bench check over USB serial ("L"): toggles the extra load, only if a load board was
// detected (the battery test page must have been opened once since boot).
void battery_ext_toggle() {
  if (!g_ext) { Serial.println("[bat] L: no load board detected (open Battery test first)"); return; }
  bool on = !digitalRead(PIN_EXT_LOAD);
  digitalWrite(PIN_EXT_LOAD, on);
  Serial.printf("[bat] L: GP14 load %s, VSYS %u mV\n", on ? "ON" : "off", adc_mv(cfg::PIN_VSYS_ADC, 3.0f));
}
