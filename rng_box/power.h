// Power latch (D003, context/power-latch.md). The board is powered only while a wake
// source or HOLD pulls the latch GATE low. Drive HOLD high first thing at boot.
#pragma once
#include <Arduino.h>

void power_hold();          // first call in setup(): keeps the 3.3 V rail on
uint32_t power_hold_us();   // microseconds from reset to power_hold() (latch test)
bool power_usb_present();   // VBUS sense (GP24)
float power_vsys_volts();   // VSYS through the onboard /3 divider (T011 calibrates)
bool power_battery_low();   // battery icon below 15% (D006). T011 stub: always false

// Battery charge estimate (T011, D032). The table comes from the T026 discharge to the
// very end (tools/battery_pct_table.py): 0% = where the box died on its own idle draw,
// not the 3.00 V power sink cutoff; 100% = just off the charger. About +/-10%.
// Vbat = the 100k/100k divider on GP27 (reads the pack on USB too); without it, VSYS
// (battery only). While charging the reading is rough: the charge current lifts Vbat, and
// the table was not made from a charge curve.
uint16_t power_vbat_mv();   // 2 x GP27; under ~2 V means no divider fitted
// % from raw readings; -1 = unknown (no divider and on USB).
int power_pct_from_mv(uint16_t vbat_mv, uint16_t vsys_mv, bool usb);
// full: on USB and the pack reads charged (Vbat at or over FULL_ON_MV raw, until it falls
// under FULL_OFF_MV): the icon shows a check mark instead of the bolt (Alec, 2026-12-17).
// The GP27 divider reads about 4% low (T026); the highest raw reading ever logged was 4115 mV.
constexpr uint16_t FULL_ON_MV = 4100, FULL_OFF_MV = 4080;
struct BatteryLevel { int8_t pct; bool usb; bool full; };
// Read at most every 5 s, cached between; fresh = read now (USB just came or went).
BatteryLevel power_battery_level(bool fresh = false);

// Releases HOLD. On battery with the latch fitted the rail drops within ~2 to 3 s and
// this never returns. It returns if the board is still powered: USB with
// cfg::STAY_ON_WITH_USB (HOLD is left high), or a bench setup without the latch.
// The caller then waits for a wake event in software (ui.cpp, standby phase).
void power_release();
