// Watchdog and boot checkpoints (0.9.54, T037). On 2026-12-21 unit 1 hung on a minute
// wake before USB started; the RTC alarm then kept it powered with nothing running, which
// would flatten the battery in about 9 days. The hardware watchdog now runs from the first
// instruction of our code: any hang reboots the chip within WDOG_MS. The 2 ms input timer
// feeds it only while the main loop has checked in within WDOG_ALIVE_MS, so a stuck main
// loop is caught too. Each boot stage is written to a watchdog scratch register, which
// survives the watchdog reset; the next boot records which stage hung (flash, rare).
#pragma once
#include <Arduino.h>

void wdog_start_early();     // first thing in the early constructor (input.cpp)
void wdog_stage(uint8_t s);  // boot checkpoint; also counts as alive
void wdog_alive();           // main loop and long waits
void wdog_feed_isr();        // input timer IRQ
void wdog_record_boot();     // in setup() once flash is usable: log a hang from the last boot
uint16_t wdog_hang_count();  // hangs recorded so far
uint8_t wdog_last_hang_stage();
