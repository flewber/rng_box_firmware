// RNG box main firmware (T007 skeleton). Raspberry Pi Pico 2, Waveshare 4.2in V2
// e-paper, DS3231, KY-040 dial, Action and Back buttons, hard power latch (D003).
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
#include "unlock.h"
#include "wdog.h"

void setup() {
  // 1. Read the wake before taking HOLD (T004 guard). The latch keeps the rail up for
  //    ~1.5 to 2 s after a tap, so there is time to look first; boot to here is ~2 ms.
  wdog_stage(2);    // 0.9.54 boot checkpoints (wdog.h); 1 = early constructor
  input_begin();    // sample the buttons while a quick tap may still be held
  wdog_stage(3);
  bool rtc_ok = rtc_begin();
  wdog_stage(4);
  bool alarm = rtc_ok && rtc_alarm2_fired();
  uint8_t held = input_held_at_boot();
  bool usb = power_usb_present();
  wdog_stage(5);
  // 2. No button, no alarm, no USB (0.9.52, T037). If the box marked a switch-off in the
  //    RTC within the last few seconds, this is the rail coming back during that switch-off
  //    (latch test REBOOT): do not take HOLD, let the latch finish. Otherwise it is a tap
  //    too quick to see, the battery being connected or the SHIM button: wake normally
  //    (until 0.9.51 every such boot was refused, which lost quick taps). Exception: the
  //    power sink (battery test rig, T026) always boots. If the rail is still up after
  //    5 s (no latch, or GATE held low by something else), boot normally.
  int32_t since_off = rtc_ok ? rtc_since_switch_off() : -1;
  wdog_stage(6);
  if (!held && !alarm && !usb && !(!rtc_ok && battery_resume_at_boot()) &&
      since_off >= 0 && since_off <= cfg::LATCH_REBOOT_WINDOW_S) {
    uint32_t t0 = millis();
    while (millis() - t0 < 5000) delay(10);
  }
  power_hold();     // 3. keep the rail on (power-latch.md)
  wdog_stage(7);
  Serial.begin(115200);  // no wait: never block a wake on USB
  // 4. Wake source. A held button wins over the alarm flag (the user is present).
  uint32_t tag = 0;
  if (rtc_ok) {
    rtc_scratch_read(tag);
    rtc_scratch_write(0);  // if power is lost before the next clean off, start with a full refresh
  }
  WakeSource wake = held ? input_wake_from(held) : alarm ? WakeSource::Alarm : WakeSource::PowerOn;
  wdog_stage(8);
  settings_load();  // reads flash only
  wdog_stage(9);
  display_begin();
  wdog_stage(10);
  wdog_record_boot();
  fault_install_trng_handler();
  Serial.printf("rng_box %s: wake %u, buttons 0x%X, alarm %d, rtc %d, tag 0x%08lX, HOLD at %lu us, %ld s since switch-off\n",
                cfg::FW_VERSION, (unsigned)wake, held, alarm, rtc_ok, (unsigned long)tag,
                (unsigned long)power_hold_us(), (long)since_off);
  Serial.printf("rng_box: user access level %u (D037: 0 developer, 1 unlocked, 4 locked demo)\n", unlock::access_level());
  wdog_stage(11);
  ui_boot(wake, tag, rtc_ok);
  wdog_stage(12);  // 12 = running (main loop)
}

void loop() {
  wdog_alive();
  ui_loop();
}

// Core 1 idles except as the extra load of the battery test's discharge steps (T026).
void setup1() {}
void loop1() { battery_burn_loop1(); }
