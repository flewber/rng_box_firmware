#include "input.h"
#include <hardware/sync.h>
#include <pico/time.h>
#include "config.h"
#include "settings.h"
#include <hardware/gpio.h>
#include "wdog.h"

// 0.9.52 (T037): sample the buttons in a constructor, before the Arduino core starts up
// and long before setup(). A quick tap was often released by the time setup() looked, so
// the wake was lost. A button seen here also takes HOLD at once. Same method as T004's
// latch_test, which caught very quick taps.
static uint8_t early_held = 0;
static uint8_t early_raw = 0xFF;      // diagnostics (T037): pin levels at the sample, bit i = pins[i]
static uint32_t early_us = 0;         // time of the sample, us since boot (0: never ran)
constexpr uint32_t EARLY_WINDOW_US = 20000;
__attribute__((constructor(101))) static void early_wake_sample() {
  wdog_start_early();  // 0.9.54: any hang from here on reboots the chip
  // 0.9.64 (D053): the gift carrier powers the encoder (KY-040 +) from GP18. Drive it high
  // before sampling, so the module's own pull-ups are up and do not read as a held dial.
  // Unit 1 has nothing on GP18 (its encoder + is on 3V3).
  gpio_init(cfg::PIN_ENC_PWR);
  gpio_set_dir(cfg::PIN_ENC_PWR, GPIO_OUT);
  gpio_put(cfg::PIN_ENC_PWR, 1);
  const uint8_t pins[3] = {(uint8_t)cfg::PIN_ENC_SW, (uint8_t)cfg::PIN_ACTION, (uint8_t)cfg::PIN_BACK};
  const uint8_t masks[3] = {BTN_DIAL, BTN_ACTION, BTN_BACK};
  for (uint8_t p : pins) {
    gpio_init(p);
    gpio_set_dir(p, GPIO_IN);
    gpio_pull_up(p);
  }
  busy_wait_us(20);  // let the internal pull-ups settle
  early_us = time_us_32();
  early_raw = 0;
  for (int i = 0; i < 3; i++) {
    if (gpio_get(pins[i])) early_raw |= 1 << i;
    else early_held |= masks[i];
  }
  // 0.9.69 (T043): keep looking for EARLY_WINDOW_US. One read missed Action presses: its
  // contact chatters for the whole press (2026-12-17 capture), so the single sample could
  // land on an open moment. The wake was then taken for a power-on, which showed the
  // splash with a full refresh and went Home instead of running the action. Any low read
  // in the window counts. The rail stays up for ~1.5 s after a tap, so 20 ms costs nothing.
  for (uint32_t t0 = time_us_32(); !early_held && time_us_32() - t0 < EARLY_WINDOW_US;) {
    for (int i = 0; i < 3; i++)
      if (!gpio_get(pins[i])) early_held |= masks[i];
    busy_wait_us(50);
  }
  if (early_held) {
    gpio_init(cfg::PIN_HOLD);
    gpio_set_dir(cfg::PIN_HOLD, GPIO_OUT);
    gpio_put(cfg::PIN_HOLD, 1);
  }
}

// 0.6.0: the buttons and the dial are serviced from a 2 ms repeating timer interrupt, not
// from ui_loop. ui_loop blocks for about 0.6 s per e-paper refresh (plus the Life
// background work), so polling there missed quick taps and turned a fast dial spin into
// one step per refresh. Now every press and every detent is queued as it happens, and
// ui_loop drains the whole queue before it draws. The queue is shared with the timer
// IRQ, so the main-loop side touches it only with interrupts off.

namespace {
struct Button {
  uint8_t pin, mask;
  bool raw, down, hold_sent, suppress;
  uint32_t t_raw, t_down;
};
Button buttons[3] = {
  {(uint8_t)cfg::PIN_ENC_SW, BTN_DIAL},
  {(uint8_t)cfg::PIN_ACTION, BTN_ACTION},
  {(uint8_t)cfg::PIN_BACK, BTN_BACK},
};
uint8_t held_at_boot = 0;

volatile int32_t enc_count = 0;   // whole detents not yet sent (D103)
volatile uint8_t enc_state = 0;
volatile int8_t enc_sub = 0;      // steps since the dial last rested (D103)

constexpr uint8_t QN = 16;
Event queue[QN];
volatile uint8_t q_head = 0, q_len = 0;
repeating_timer_t poll_timer;

void push(Event e) {  // timer IRQ only
  if (q_len < QN) queue[(q_head + q_len++) % QN] = e;
}

// Gray-code transition table: index = previous AB << 2 | current AB.
// D103 (0.9.100): a detent counts when the dial comes back to its rest state (A = B = 1,
// measured 2026-12-08) with at least half a detent of steps one way. Until then the raw
// step count was divided by 4 and the remainder carried on: one bounced or missed edge
// left a remainder of 1 to 3, and the next turn the other way then fell short (+3 - 4 = -1:
// no event). Unlock codes alternate directions, so turns were often missed (Alec). Syncing
// at rest throws any remainder away at every detent.
void enc_isr() {
  static const int8_t TABLE[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};
  uint8_t ab = (digitalRead(cfg::PIN_ENC_A) << 1) | digitalRead(cfg::PIN_ENC_B);
  enc_state = ((enc_state << 2) | ab) & 0x0F;
  int8_t sub = enc_sub + TABLE[enc_state];
  if (ab == 3) {  // at rest
    if (sub >= cfg::ENC_STEPS_PER_DETENT / 2) enc_count++;
    else if (sub <= -cfg::ENC_STEPS_PER_DETENT / 2) enc_count--;
    sub = 0;
  }
  enc_sub = sub > 8 ? 8 : sub < -8 ? -8 : sub;  // a dial left half-turned and bouncing cannot run away
}

void update(Button& b, uint32_t now) {
  bool raw = digitalRead(b.pin) == LOW;
  if (raw != b.raw) { b.raw = raw; b.t_raw = now; }
  // Press on the first low sample; release only after RELEASE_MS of steady high, so a
  // chattering contact gives exactly one press (config.h).
  bool change = b.down ? (!raw && now - b.t_raw >= cfg::RELEASE_MS) : raw;
  if (change) {
    b.down = raw;
    if (raw) {
      b.t_down = now;
      b.hold_sent = false;
      if (!b.suppress && b.mask == BTN_ACTION) push(Event::Action);
      if (!b.suppress && b.mask == BTN_BACK) push(Event::Back);
    } else {
      if (!b.suppress && b.mask == BTN_DIAL && !b.hold_sent) push(Event::Click);
      b.suppress = false;
    }
  }
  if (b.down && !b.suppress && b.mask == BTN_DIAL && !b.hold_sent &&
      now - b.t_down >= cfg::DIAL_HOLD_MS) {
    b.hold_sent = true;
    push(Event::Hold);
  }
  // D027: holding the Action button 5 s goes to standby. The press itself already sent
  // Action, so the action runs first; the hold only adds the standby.
  if (b.down && !b.suppress && b.mask == BTN_ACTION && !b.hold_sent &&
      now - b.t_down >= cfg::ACTION_HOLD_MS) {
    b.hold_sent = true;
    push(Event::ActionHold);
  }
}
// Every 2 ms: debounce the buttons, and turn whole dial detents into turn events.
bool poll_cb(repeating_timer_t*) {
  wdog_feed_isr();
  uint32_t now = millis();
  for (auto& b : buttons) update(b, now);
  // enc_count is written by the pin ISRs; read and adjust it with interrupts off.
  uint32_t irq = save_and_disable_interrupts();
  int n = enc_count;  // whole detents, either sign (D103: counted at rest by enc_isr)
  enc_count = 0;
  restore_interrupts(irq);
  // Direction: cfg::ENC_CW_IS_NEGATIVE (measured on the carrier), swapped by the
  // Settings > Dial direction option.
  const bool neg = cfg::ENC_CW_IS_NEGATIVE != (settings().dial_reversed != 0);
  const Event up = neg ? Event::TurnCCW : Event::TurnCW;
  const Event down = neg ? Event::TurnCW : Event::TurnCCW;
  for (; n > 0; n--) push(up);
  for (; n < 0; n++) push(down);
  return true;  // keep repeating
}
}  // namespace

void input_begin() {
  for (auto& b : buttons) pinMode(b.pin, INPUT_PULLUP);
  pinMode(cfg::PIN_ENC_A, INPUT_PULLUP);  // module has 10k pull-ups too (T006 note)
  pinMode(cfg::PIN_ENC_B, INPUT_PULLUP);
  delayMicroseconds(50);  // let the internal pull-ups settle before sampling
  uint32_t now = millis();
  for (auto& b : buttons) {
    b.raw = b.down = digitalRead(b.pin) == LOW;
    b.suppress = b.down;
    b.t_raw = b.t_down = now;
    if (b.down) held_at_boot |= b.mask;
  }
  held_at_boot |= early_held;  // a tap already released by now still counts as the wake
  enc_state = (digitalRead(cfg::PIN_ENC_A) << 1) | digitalRead(cfg::PIN_ENC_B);
  attachInterrupt(digitalPinToInterrupt(cfg::PIN_ENC_A), enc_isr, CHANGE);
  attachInterrupt(digitalPinToInterrupt(cfg::PIN_ENC_B), enc_isr, CHANGE);
  add_repeating_timer_ms(-2, poll_cb, nullptr, &poll_timer);  // negative: 2 ms start to start
}

uint8_t input_held_at_boot() { return held_at_boot; }
uint8_t input_early_held() { return early_held; }
uint32_t input_early_us() { return early_us; }

uint8_t input_raw_buttons() {
  uint8_t m = 0;
  for (auto& b : buttons) if (digitalRead(b.pin) == LOW) m |= b.mask;
  return m;
}

WakeSource input_wake_from(uint8_t m) {
  if (m & BTN_ACTION) return WakeSource::Action;
  if (m & BTN_DIAL) return WakeSource::Dial;
  if (m & BTN_BACK) return WakeSource::Back;
  return WakeSource::PowerOn;
}

void input_suppress_held() {
  noInterrupts();
  uint32_t now = millis();
  for (auto& b : buttons) {
    if (digitalRead(b.pin) == LOW) {
      b.raw = b.down = b.suppress = true;
      b.t_raw = b.t_down = now;
    }
  }
  q_len = 0;  // the timer may already have queued the wake press itself
  interrupts();
}

void input_flush() {
  noInterrupts();
  q_len = 0;
  enc_count = 0;
  enc_sub = 0;
  interrupts();
}

Event input_poll(uint32_t) {
  noInterrupts();
  Event e = Event::None;
  if (q_len) {
    e = queue[q_head];
    q_head = (q_head + 1) % QN;
    q_len--;
  }
  interrupts();
  return e;
}
