// T004 latch bench test (power latch, D003/D014) with the spurious-boot guard.
//
// Wake rules (the same rules the main firmware should use):
//  1. In a C++ constructor (before setup) read the buttons. If one is pressed,
//     assert HOLD (GP15) at once: a quick tap only holds power for ~1.6 s.
//  2. Otherwise read the DS3231 Alarm 2 flag over I2C1 (GP6/GP7). An alarm
//     keeps SQW, and so GATE, low by itself until the flag is cleared, so
//     there is no hurry. If it is set, assert HOLD.
//  3. Otherwise the boot is spurious (battery plugged in, or a brownout reset
//     during switch-off): never assert HOLD, so the latch finishes turning off.
//
// LED: 3 fast blinks = button wake; 2 slow blinks = RTC alarm wake;
//      1 long blink = spurious, HOLD not asserted (still running after that
//      only if USB or a GATE-to-GND jumper keeps the rail up).
//      After a real wake: 1 Hz blink for ~10 s, then HOLD released,
//      then fast flicker until the latch cuts power.

#include <Arduino.h>
#include <Wire.h>
#include "hardware/gpio.h"

static const uint PIN_HOLD = 15;
static const uint PIN_BUTTONS[] = {12, 13, 14};  // encoder SW, Generate, Back
static const uint PIN_SDA = 6, PIN_SCL = 7;
static const uint8_t RTC_ADDR = 0x68, RTC_STATUS = 0x0F, A2F = 0x02;

static bool button_wake = false;

__attribute__((constructor(101))) static void early_wake_check() {
  gpio_init(PIN_HOLD);
  gpio_set_dir(PIN_HOLD, GPIO_OUT);
  gpio_put(PIN_HOLD, 0);
  for (uint p : PIN_BUTTONS) {
    gpio_init(p);
    gpio_set_dir(p, GPIO_IN);
    gpio_pull_up(p);
  }
  busy_wait_us(20);  // let the internal pull-ups settle
  for (uint p : PIN_BUTTONS) {
    if (!gpio_get(p)) button_wake = true;
  }
  if (button_wake) gpio_put(PIN_HOLD, 1);
}

// Returns true if the DS3231 answers and its Alarm 2 flag is set.
static bool rtc_alarm_pending() {
  Wire1.setSDA(PIN_SDA);
  Wire1.setSCL(PIN_SCL);
  Wire1.begin();
  Wire1.beginTransmission(RTC_ADDR);
  Wire1.write(RTC_STATUS);
  if (Wire1.endTransmission(false) != 0) return false;  // no RTC on the bus
  if (Wire1.requestFrom(RTC_ADDR, (uint8_t)1) != 1) return false;
  return Wire1.read() & A2F;
}

static void rtc_clear_alarm() {
  Wire1.beginTransmission(RTC_ADDR);
  Wire1.write(RTC_STATUS);
  if (Wire1.endTransmission(false) != 0) return;
  if (Wire1.requestFrom(RTC_ADDR, (uint8_t)1) != 1) return;
  uint8_t s = Wire1.read();
  Wire1.beginTransmission(RTC_ADDR);
  Wire1.write(RTC_STATUS);
  Wire1.write(s & ~A2F);
  Wire1.endTransmission();
}

static void blink(int n, int on_ms, int off_ms) {
  for (int i = 0; i < n; i++) {
    digitalWrite(LED_BUILTIN, HIGH);
    delay(on_ms);
    digitalWrite(LED_BUILTIN, LOW);
    delay(off_ms);
  }
}

void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
  bool alarm_wake = false;
  if (!button_wake) {
    alarm_wake = rtc_alarm_pending();
    if (alarm_wake) gpio_put(PIN_HOLD, 1);
  }

  if (button_wake) {
    blink(3, 100, 100);
  } else if (alarm_wake) {
    blink(2, 400, 300);
  } else {
    blink(1, 1500, 200);  // spurious: HOLD stays low, the latch turns us off
    return;
  }
  delay(500);
  blink(10, 100, 900);  // about 10 s held on
  if (alarm_wake) rtc_clear_alarm();  // SQW must release GATE before HOLD drops
  gpio_put(PIN_HOLD, 0);  // release: latch should cut power about 2 to 3 s later
}

void loop() {
  // Still running means the latch has not cut power yet (or USB / a GATE
  // jumper keeps the rail up).
  blink(1, 50, 250);
}
