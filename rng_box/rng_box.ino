// RNG box main firmware (T007 skeleton). Raspberry Pi Pico 2, Waveshare 4.2in V2
// e-paper, DS3231, KY-040 dial, Generate and Back buttons, hard power latch (D003).
// No radio hardware or code (D001). Every random value comes from the RP2350 TRNG
// through trng/ (D018); there is no PRNG anywhere (D019).
//
// Modules: power (latch), rtc (DS3231), input (dial, buttons), display (e-paper and
// refresh scheduler), draw (shared look), settings (flash), fault, ui (screens,
// standby), modes + mode_* (RNG T008, Clock T010, Life T009).
#include "config.h"
#include "display.h"
#include "fault.h"
#include "input.h"
#include "modes.h"
#include "power.h"
#include "rtc.h"
#include "settings.h"
#include "ui.h"

void setup() {
  power_hold();     // 1. keep the rail on before anything else (power-latch.md)
  input_begin();    // 2. sample the buttons while a quick tap may still be held
  Serial.begin(115200);  // no wait: never block a wake on USB
  bool rtc_ok = rtc_begin();
  // 3. Wake source. A held button wins over the alarm flag (the user is present).
  uint32_t tag = 0;
  bool alarm = false;
  if (rtc_ok) {
    alarm = rtc_alarm2_fired();
    rtc_scratch_read(tag);
    rtc_scratch_write(0);  // if power is lost before the next clean off, start with a full refresh
  }
  uint8_t held = input_held_at_boot();
  WakeSource wake = held ? input_wake_from(held) : alarm ? WakeSource::Alarm : WakeSource::PowerOn;
  settings_load();  // reads flash only
  display_begin();
  fault_install_trng_handler();
  Serial.printf("rng_box %s: wake %u, buttons 0x%X, alarm %d, rtc %d, tag 0x%08lX\n",
                cfg::FW_VERSION, (unsigned)wake, held, alarm, rtc_ok, (unsigned long)tag);
  ui_boot(wake, tag, rtc_ok);
}

void loop() { ui_loop(); }

// Core 1 idles except as the extra load of the battery test's discharge steps (T026).
void setup1() {}
void loop1() { battery_burn_loop1(); }
