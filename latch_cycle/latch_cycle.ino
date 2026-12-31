// latch_cycle (bench tool, carrier pins, T038): hold the latch 10 s, release HOLD,
// and wait for Back to wake it again. Loop.
//   Boot (or Back press while still powered): HOLD (GP26) high, Pico LED on, 10 s.
//   Then HOLD low, LED off. With a working latch the power is cut here, and the next Back
//   press is a fresh boot. If still running 5 s after the release, the LED blinks (1 Hz)
//   and serial says so; a Back press then starts the next 10 s hold anyway.
// Before each release the RTC alarm interrupt is switched off and its flags cleared: rng_box
// leaves the minute alarm armed, and SQW would then hold GATE low and look like a latch fault.
// Works with USB in too: the port disappearing at the release means the latch cut the power.
// Serial (USB) prints each step.
#include <Arduino.h>
#include <Wire.h>
#include "hardware/gpio.h"
#include <bench_clear.h>  // hold Generate 5 s: clear the screen to white

constexpr uint PIN_HOLD = 26, PIN_BACK = 13, PIN_ACT = 22, PIN_SW = 19;
constexpr uint32_t HOLD_MS = 10000, STAYED_MS = 5000;

__attribute__((constructor(101))) static void early_hold() {  // take HOLD before the core starts
  gpio_init(PIN_HOLD); gpio_set_dir(PIN_HOLD, GPIO_OUT); gpio_put(PIN_HOLD, 1);
}

static bool rtc_quiet() {  // A2IE and A1IE off, A2F and A1F cleared; false: no RTC answers
  const uint8_t RTC = 0x68, REGS[2] = {0x0E, 0x0F};
  for (uint8_t reg : REGS) {  // the low two bits are the enables (0x0E) and the flags (0x0F)
    Wire1.beginTransmission(RTC); Wire1.write(reg);
    if (Wire1.endTransmission(false) != 0 || Wire1.requestFrom(RTC, (uint8_t)1) != 1) return false;
    const uint8_t v = Wire1.read() & ~0x03;
    Wire1.beginTransmission(RTC); Wire1.write(reg); Wire1.write(v);
    if (Wire1.endTransmission() != 0) return false;
  }
  return true;
}

static void hold_cycle(const char* why) {
  digitalWrite(PIN_HOLD, HIGH); digitalWrite(LED_BUILTIN, HIGH);
  Serial.printf("%7lu ms  %s: HOLD high for 10 s\n", millis(), why);
  for (int s = 10; s > 0; s--) { Serial.printf("%7lu ms    %d\n", millis(), s); delay(1000); }
  Serial.printf("%7lu ms  RTC alarm %s\n", millis(), rtc_quiet() ? "off, flags cleared" : "not touched: no RTC found");
  Serial.printf("%7lu ms  HOLD low (latch should cut power now). Back: %d Action: %d Dial: %d (0 = pressed)\n",
                millis(), digitalRead(PIN_BACK), digitalRead(PIN_ACT), digitalRead(PIN_SW));
  Serial.flush();
  digitalWrite(PIN_HOLD, LOW); digitalWrite(LED_BUILTIN, LOW);
}

void setup() {
  pinMode(PIN_HOLD, OUTPUT); digitalWrite(PIN_HOLD, HIGH);
  pinMode(LED_BUILTIN, OUTPUT);
  pinMode(PIN_BACK, INPUT_PULLUP); pinMode(PIN_ACT, INPUT_PULLUP); pinMode(PIN_SW, INPUT_PULLUP);
  Wire1.setSDA(14); Wire1.setSCL(15); Wire1.begin();
  Serial.begin(115200);
  for (uint32_t t = millis(); !Serial && millis() - t < 1500;) delay(10);
  Serial.printf("\n=== latch_cycle === boot, Back %s\n", digitalRead(PIN_BACK) ? "released" : "held");
  hold_cycle("boot");
}

void loop() {
  static uint32_t released_at = millis();
  static bool reported = false;
  uint32_t off = millis() - released_at;
  if (!reported && off >= STAYED_MS) {
    reported = true;
    Serial.printf("%7lu ms  STILL ON %lu ms after HOLD low: something holds GATE low. Press Back to hold again.\n",
                  millis(), off);
  }
  if (reported) digitalWrite(LED_BUILTIN, (millis() / 500) & 1);
  if (digitalRead(PIN_BACK) == LOW) {
    delay(20);
    if (digitalRead(PIN_BACK) == LOW) {
      hold_cycle("Back pressed (still powered)");
      released_at = millis();
      reported = false;
    }
  }
  delay(5);
}
