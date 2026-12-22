// Latch test (T004 / T022): checks the power latch on the real build, with no meter.
// Settings > Latch test. Each test switches the box off for real, then judges the wake:
//   Dial / Action / Back: HOLD drops; Alec waits until it is off, then taps that button.
//   Alarm: the RTC minute alarm is armed; it should wake the box at the next whole minute.
//   Run all: the four in a row. After each wake the page shows the result and switches off
//   again 5 s later for the next one (Back cancels).
// Before switching off the page saves a "pending" record to flash (a test, not a routine
// wake: one small write per run). The next boot sees it and judges the wake:
//   PASS       woke by the expected source.
//   REBOOT     woke with no button and no alarm within 15 s of switching off: the rail
//              dropped and came back by itself (regulator brownout, T004 risk 2).
//   NO BTN     woke with no button seen, later than that: a tap too quick for the boot
//              read, or a battery reconnect.
//   OTHER WAKE woke by a different button or the alarm.
//   STAYED ON  still running 5 s after HOLD dropped: something holds GATE low (USB, a held
//              button, the RTC alarm flag), or the latch does not switch.
// Also shown: seconds off (RTC), boot-to-HOLD time (microseconds from reset to
// power_hold()) and VSYS before switching off. USB must be out: with USB the firmware
// keeps the box on (cfg::STAY_ON_WITH_USB), so the page refuses to start.
#include <LittleFS.h>
#include "draw.h"
#include "input.h"
#include "modes.h"
#include "power.h"
#include "rtc.h"
#include "wdog.h"

namespace {
constexpr const char* PATH = "/latch_test.bin";
constexpr uint32_t MAGIC = 0x1A7C4E52;
constexpr int64_t REBOOT_S = 15;
constexpr uint32_t NEXT_MS = 5000;  // Run all: pause between tests
constexpr uint8_t HIST = 4;

enum Kind : uint8_t { K_NONE = 0, K_DIAL, K_GEN, K_BACK, K_ALARM, K_COUNT };
const char* const KIND_NAME[] = {"", "Dial", "Action", "Back", "Alarm"};
const char* const KIND_ASK[] = {"", "tap the dial button.", "tap the Action button.", "tap Back.",
                                "wait for the alarm."};
enum Outcome : uint8_t { O_PASS = 1, O_REBOOT, O_NO_BTN, O_STAYED_ON, O_WRONG_WAKE };
// 0.9.54: a wake with no button seen soon after the test is a tap too quick for the chip to
// see (D044), not a reboot: those are refused within 2 s of the switch-off mark.
const char* const OUT_NAME[] = {"", "PASS", "WOKE", "NO BTN", "STAYED ON", "OTHER WAKE"};
const char* const WAKE_NAME[] = {"no button", "alarm", "dial", "Action", "Back"};

// Options on the page, in order.
const char* const OPTIONS[] = {"Run all 4", "Dial button", "Action button", "Back button",
                               "Alarm (next minute)"};
constexpr uint8_t N_OPT = 5;

struct Result {  // 12 bytes
  uint8_t kind, outcome, wake, pad;
  int32_t off_s;      // -1: unknown (no RTC)
  uint16_t hold_us;   // reset to HOLD, capped
  uint16_t vsys_mv;   // VSYS before switching off
};

struct Store {
  uint32_t magic;
  uint8_t pending, n, seq_next, pad;  // seq_next: Run all, the test after this one
  uint32_t t_off;     // RTC unix at release (0: no RTC)
  uint16_t vsys_off, pad2;
  Result hist[HIST];  // newest first
};

bool fs() {
  static bool tried = false, ok = false;
  if (!tried) { tried = true; ok = LittleFS.begin(); }
  return ok;
}

Store g_st{};
bool g_loaded = false;

void load() {
  if (g_loaded) return;
  g_loaded = true;
  Store s{};
  if (fs()) {
    File f = LittleFS.open(PATH, "r");
    if (f && f.read((uint8_t*)&s, sizeof s) == sizeof s && s.magic == MAGIC) g_st = s;
    if (f) f.close();
  }
  if (g_st.magic != MAGIC) { g_st = Store{}; g_st.magic = MAGIC; }
}

void save() {
  if (!fs()) return;
  File f = LittleFS.open(PATH, "w");
  if (f) { f.write((const uint8_t*)&g_st, sizeof g_st); f.close(); }
}

void push(const Result& r) {
  for (int i = HIST - 1; i > 0; i--) g_st.hist[i] = g_st.hist[i - 1];
  g_st.hist[0] = r;
  if (g_st.n < HIST) g_st.n++;
  Serial.printf("[latch] %s %s: wake %s, off %ld s, HOLD %u us, VSYS %u mV\n", KIND_NAME[r.kind],
                OUT_NAME[r.outcome], WAKE_NAME[r.wake], (long)r.off_s, r.hold_us, r.vsys_mv);
}

uint16_t vsys_mv() { return (uint16_t)lroundf(power_vsys_volts() * 1000.0f); }

class LatchMode : public Mode {
 public:
  const char* title() const override { return "Latch test"; }

  void enter() override {
    load();
    arm_ = 0;
    msg_ = nullptr;
    if (g_st.seq_next) {  // Run all: next test after a pause
      kind_ = g_st.seq_next;
      next_at_ = millis() + NEXT_MS;
      counting_ = true;
    } else {
      counting_ = false;
    }
  }

  void leave() override {
    if (counting_ || g_st.seq_next) { g_st.seq_next = K_NONE; save(); counting_ = false; }
  }

  bool on_event(Event e) override {
    if (arm_) return true;
    if (counting_) {
      if (e == Event::Back) {  // cancel Run all
        counting_ = false;
        g_st.seq_next = K_NONE;
        save();
        msg_ = "Run all cancelled.";
        return true;
      }
      return true;
    }
    if (e == Event::TurnCW && sel_ + 1 < N_OPT) { sel_++; return true; }
    if (e == Event::TurnCCW && sel_ > 0) { sel_--; return true; }
    if (e == Event::TurnCW || e == Event::TurnCCW) return true;
    return false;
  }

  void generate() override {
    if (arm_ || counting_) return;
    seq_ = sel_ == 0;
    start(seq_ ? K_DIAL : (Kind)sel_);
  }

  bool tick(uint32_t) override {
    if (counting_) {
      int32_t left = (int32_t)(next_at_ - millis());
      int s = left > 0 ? (left + 999) / 1000 : 0;
      if (s != shown_s_) { shown_s_ = s; if (left > 0) return true; }
      if (left <= 0) { counting_ = false; seq_ = true; start((Kind)kind_); return true; }
      return false;
    }
    if (arm_ == 1) { arm_ = 2; return true; }  // the "switching off" frame goes out first
    if (arm_ != 2) return false;
    arm_ = 0;
    release();
    return true;
  }

  void render(GFXcanvas1& c) override {
    char b[64];
    c.setTextWrap(false);
    draw::title(c, "Latch test");
    if (arm_) {
      snprintf(b, sizeof b, "%s test", KIND_NAME[kind_]);
      draw::text_at(c, b, 14, 84, draw::FONT_MED);
      draw::text_at(c, "Switching off. When off,", 14, 124, draw::FONT_SMALL);
      draw::text_at(c, KIND_ASK[kind_], 14, 150, draw::FONT_SMALL);
      return;
    }
    int y = 64;
    if (msg_) { draw::text_at(c, msg_, 14, y, draw::FONT_SMALL); y += 22; }
    if (g_st.n == 0 && !msg_) { draw::text_at(c, "No results yet. USB out.", 14, y, draw::FONT_SMALL); y += 22; }
    for (uint8_t i = 0; i < g_st.n && y < 160; i++) {
      const Result& r = g_st.hist[i];
      if (r.outcome == O_PASS || r.outcome == O_STAYED_ON)
        snprintf(b, sizeof b, "%s: %s", KIND_NAME[r.kind], OUT_NAME[r.outcome]);
      else
        snprintf(b, sizeof b, "%s: %s (%s)", KIND_NAME[r.kind], OUT_NAME[r.outcome], WAKE_NAME[r.wake]);
      if (r.off_s >= 0 && r.outcome != O_STAYED_ON) {
        size_t l = strlen(b);
        snprintf(b + l, sizeof b - l, ", off %lds", (long)r.off_s);
      }
      draw::text_at(c, b, 14, y, draw::FONT_SMALL);
      y += 22;
    }
    if (g_st.n && g_st.hist[0].outcome != O_STAYED_ON) {
      snprintf(b, sizeof b, "HOLD %u us, hangs %u (step %u)", g_st.hist[0].hold_us, wdog_hang_count(), wdog_last_hang_stage());
      draw::text_at(c, b, 14, y, draw::FONT_SMALL);
    }
    if (counting_) {
      snprintf(b, sizeof b, "Next: %s in %d s", KIND_NAME[kind_], shown_s_);
      draw::text_at(c, b, 14, 230, draw::FONT_MED);
      draw::text_at(c, "Back cancels.", 14, 262, draw::FONT_SMALL);
      return;
    }
    for (uint8_t i = 0; i < N_OPT; i++) {
      int yy = 184 + i * 22;
      snprintf(b, sizeof b, "%s %s", i == sel_ ? ">" : " ", OPTIONS[i]);
      draw::text_at(c, b, 14, yy, draw::FONT_SMALL);
    }
  }

  uint32_t idle_timeout_ms() const override { return cfg::IDLE_STANDBY_MS; }

 private:
  void start(Kind k) {
    if (power_usb_present()) { msg_ = "Unplug USB first."; seq_ = false; return; }
    int64_t t;
    if (k == K_ALARM && !rtc_read_unix(t)) {
      msg_ = "Alarm test needs the RTC.";
      if (seq_) { g_st.seq_next = K_NONE; save(); }
      seq_ = false;
      return;
    }
    msg_ = nullptr;
    kind_ = k;
    arm_ = 1;
  }

  void release() {
    int64_t t = 0;
    bool rtc = rtc_read_unix(t);
    g_st.pending = kind_;
    g_st.seq_next = (seq_ && kind_ + 1 < K_COUNT) ? kind_ + 1 : K_NONE;
    g_st.t_off = rtc ? (uint32_t)t : 0;
    g_st.vsys_off = vsys_mv();
    save();
    if (rtc) {
      rtc_set_minute_alarm(kind_ == K_ALARM);
      rtc_mark_switch_off();    // after the alarm write, which clears the mark (0.9.52)
      rtc_clear_alarm_flags();  // SQW must be released or the latch stays on
    }
    Serial.printf("[latch] %s test: HOLD low\n", KIND_NAME[kind_]);
    power_release();  // on battery with a working latch this never returns
    // Still powered 5 s later.
    Result r{kind_, O_STAYED_ON, 0, 0, -1, 0, g_st.vsys_off};
    g_st.pending = K_NONE;
    g_st.seq_next = K_NONE;
    seq_ = false;
    push(r);
    save();
    uint8_t held = input_raw_buttons();
    if (power_usb_present()) msg_ = "Stayed on: USB is in.";
    else if (held) msg_ = "Stayed on: button held.";
    else if (rtc && rtc_alarm2_fired()) msg_ = "Stayed on: RTC alarm.";
    else msg_ = "Stayed on: latch?";
    if (rtc) rtc_set_minute_alarm(false);
  }

  uint8_t sel_ = 0, arm_ = 0, kind_ = K_DIAL;
  bool seq_ = false, counting_ = false;
  int shown_s_ = -1;
  uint32_t next_at_ = 0;
  const char* msg_ = nullptr;
};

LatchMode g_mode;
}  // namespace

Mode& latch_mode() { return g_mode; }

// At boot, before anything else looks at the wake: if a latch test switched the box off,
// judge this wake, store the result and return true (the UI then opens the page).
bool latch_test_boot(WakeSource w, bool rtc_ok) {
  load();
  if (g_st.pending == K_NONE) return false;
  uint8_t kind = g_st.pending;
  int64_t now = 0;
  int32_t off = -1;
  if (rtc_ok && g_st.t_off && rtc_read_unix(now)) off = (int32_t)(now - g_st.t_off);
  WakeSource want = kind == K_DIAL ? WakeSource::Dial : kind == K_GEN ? WakeSource::Action
                  : kind == K_BACK ? WakeSource::Back : WakeSource::Alarm;
  Outcome o;
  if (w == want) o = O_PASS;
  else if (w == WakeSource::PowerOn) o = (off >= 0 && off < REBOOT_S) ? O_REBOOT : O_NO_BTN;
  else o = O_WRONG_WAKE;
  uint32_t h = power_hold_us();
  Result r{kind, (uint8_t)o, (uint8_t)w, input_early_held(), off, (uint16_t)(h > 65535 ? 65535 : h), g_st.vsys_off};
  g_st.pending = K_NONE;
  push(r);
  save();
  if (rtc_ok) {
    rtc_set_minute_alarm(false);
    rtc_clear_alarm_flags();
  }
  return true;
}
