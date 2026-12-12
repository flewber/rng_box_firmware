// Power latch (D003, context/power-latch.md). The board is powered only while a wake
// source or HOLD pulls the latch GATE low. Drive HOLD high first thing at boot.
#pragma once
#include <Arduino.h>

void power_hold();          // first call in setup(): keeps the 3.3 V rail on
uint32_t power_hold_us();   // microseconds from reset to power_hold() (latch test)
bool power_usb_present();   // VBUS sense (GP24)
float power_vsys_volts();   // VSYS through the onboard /3 divider (T011 calibrates)
bool power_battery_low();   // battery icon below 15% (D006). T011 stub: always false

// Releases HOLD. On battery with the latch fitted the rail drops within ~2 to 3 s and
// this never returns. It returns if the board is still powered: USB with
// cfg::STAY_ON_WITH_USB (HOLD is left high), or a bench setup without the latch.
// The caller then waits for a wake event in software (ui.cpp, standby phase).
void power_release();
