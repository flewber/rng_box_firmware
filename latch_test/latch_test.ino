// T004 latch bench test (power latch, D003/D014).
// Asserts HOLD (GP15) as early as possible, in a C++ constructor that runs
// before setup(), and samples the Back button (GP14) at that same moment.
// Then it shows on the LED whether the button was still seen pressed,
// keeps power on for 10 s, and releases HOLD so the latch switches off.
// HOLD is released even on USB, so the shutdown can be watched on the bench.
//
// LED: 3 fast blinks = Back was still pressed at the earliest read;
//      1 long blink  = it was already released (a quick tap would be missed).
//      Then a slow 1 Hz blink while held, then off.
// Scope: EN (pin 37) rising to GATE falling to ~0 V is the boot-to-HOLD time.

#include <Arduino.h>
#include "hardware/gpio.h"

static const uint PIN_HOLD = 15;
static const uint PIN_BACK = 14;
static bool back_pressed_at_boot = false;

__attribute__((constructor(101))) static void early_hold() {
  gpio_init(PIN_HOLD);
  gpio_set_dir(PIN_HOLD, GPIO_OUT);
  gpio_put(PIN_HOLD, 1);
  gpio_init(PIN_BACK);
  gpio_set_dir(PIN_BACK, GPIO_IN);
  gpio_pull_up(PIN_BACK);
  busy_wait_us(20);  // let the internal pull-up settle
  back_pressed_at_boot = !gpio_get(PIN_BACK);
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
  if (back_pressed_at_boot) blink(3, 100, 100);
  else blink(1, 800, 200);
  delay(500);
  blink(10, 100, 900);  // about 10 s held on
  gpio_put(PIN_HOLD, 0);  // release: latch should cut power about 2 to 3 s later
}

void loop() {
  // Still running means the latch has not cut power yet (or GATE is held low).
  blink(1, 50, 250);
}
