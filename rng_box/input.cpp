#include "input.h"
#include "config.h"

namespace {
struct Button {
  uint8_t pin, mask;
  bool raw, down, hold_sent, suppress;
  uint32_t t_raw, t_down;
};
Button buttons[3] = {
  {(uint8_t)cfg::PIN_ENC_SW, BTN_DIAL},
  {(uint8_t)cfg::PIN_GENERATE, BTN_GENERATE},
  {(uint8_t)cfg::PIN_BACK, BTN_BACK},
};
uint8_t held_at_boot = 0;

volatile int32_t enc_count = 0;
volatile uint8_t enc_state = 0;

Event queue[8];
uint8_t q_head = 0, q_len = 0;

void push(Event e) {
  if (q_len < sizeof queue / sizeof queue[0]) queue[(q_head + q_len++) % 8] = e;
}

// Gray-code transition table: index = previous AB << 2 | current AB.
void enc_isr() {
  static const int8_t TABLE[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};
  uint8_t ab = (digitalRead(cfg::PIN_ENC_A) << 1) | digitalRead(cfg::PIN_ENC_B);
  enc_state = ((enc_state << 2) | ab) & 0x0F;
  enc_count += TABLE[enc_state];
}

void update(Button& b, uint32_t now) {
  bool raw = digitalRead(b.pin) == LOW;
  if (raw != b.raw) { b.raw = raw; b.t_raw = now; }
  if (now - b.t_raw >= cfg::DEBOUNCE_MS && raw != b.down) {
    b.down = raw;
    if (raw) {
      b.t_down = now;
      b.hold_sent = false;
      if (!b.suppress && b.mask == BTN_GENERATE) push(Event::Generate);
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
  enc_state = (digitalRead(cfg::PIN_ENC_A) << 1) | digitalRead(cfg::PIN_ENC_B);
  attachInterrupt(digitalPinToInterrupt(cfg::PIN_ENC_A), enc_isr, CHANGE);
  attachInterrupt(digitalPinToInterrupt(cfg::PIN_ENC_B), enc_isr, CHANGE);
}

uint8_t input_held_at_boot() { return held_at_boot; }

uint8_t input_raw_buttons() {
  uint8_t m = 0;
  for (auto& b : buttons) if (digitalRead(b.pin) == LOW) m |= b.mask;
  return m;
}

WakeSource input_wake_from(uint8_t m) {
  if (m & BTN_GENERATE) return WakeSource::Generate;
  if (m & BTN_DIAL) return WakeSource::Dial;
  if (m & BTN_BACK) return WakeSource::Back;
  return WakeSource::PowerOn;
}

void input_suppress_held() {
  uint32_t now = millis();
  for (auto& b : buttons) {
    if (digitalRead(b.pin) == LOW) {
      b.raw = b.down = b.suppress = true;
      b.t_raw = b.t_down = now;
    }
  }
}

void input_flush() {
  q_len = 0;
  noInterrupts();
  enc_count = 0;
  interrupts();
}

Event input_poll(uint32_t now) {
  for (auto& b : buttons) update(b, now);
  noInterrupts();
  int32_t c = enc_count;
  if (c >= cfg::ENC_STEPS_PER_DETENT) enc_count -= cfg::ENC_STEPS_PER_DETENT;
  else if (c <= -cfg::ENC_STEPS_PER_DETENT) enc_count += cfg::ENC_STEPS_PER_DETENT;
  interrupts();
  // Direction: cfg::ENC_CW_IS_NEGATIVE (measured on the carrier).
  const Event up = cfg::ENC_CW_IS_NEGATIVE ? Event::TurnCCW : Event::TurnCW;
  const Event down = cfg::ENC_CW_IS_NEGATIVE ? Event::TurnCW : Event::TurnCCW;
  if (c >= cfg::ENC_STEPS_PER_DETENT) push(up);
  else if (c <= -cfg::ENC_STEPS_PER_DETENT) push(down);
  if (!q_len) return Event::None;
  Event e = queue[q_head];
  q_head = (q_head + 1) % 8;
  q_len--;
  return e;
}
