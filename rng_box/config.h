// RNG box firmware: pins, timings and build-wide constants.
// Pins follow the planning repo's decisions D024 and D025 (carrier). Do not change a
// pin here without a decision there.
#pragma once
#include <Arduino.h>

namespace cfg {

constexpr const char* FW_VERSION = "1.0.2";
// T040 bench check of the battery empty page: true raises the empty threshold to 4.22 V VSYS
// (about 97% on the T026 table; from a full charge, roughly 3 to 8 h of Life at ~25 mA), and
// the page says TEST BUILD. Never ship it true.
constexpr bool EMPTY_TEST_BUILD = false;

// Pin map. Default = the soldered carrier perfboard (planning repo D024, plus D025: HOLD = GP26).
// Build with -DRNG_BENCH (or #define it above this include) for the old breadboard bench pins.
#ifndef RNG_BENCH
// Display (SPI0: SCK GP2, TX GP3), Waveshare 4.2in V2, SSD1683 (D004).
constexpr int PIN_EPD_SCK = 2, PIN_EPD_MOSI = 3, PIN_EPD_CS = 1;
constexpr int PIN_EPD_DC = 4, PIN_EPD_RST = 5, PIN_EPD_BUSY = 0;
// DS3231 on I2C1 (SDA GP14, SCL GP15). SQW goes to the latch GATE only, never to a Pico pin.
constexpr int PIN_RTC_SDA = 14, PIN_RTC_SCL = 15;
// Inputs, active low, internal pull-ups. ENC_A = KY-040 CLK, ENC_B = KY-040 DT.
constexpr int PIN_ENC_A = 21, PIN_ENC_B = 20, PIN_ENC_SW = 19;
constexpr int PIN_ACTION = 22, PIN_BACK = 13;
// Encoder power (D053, gift carrier): KY-040 + on GP18 (pin 24), driven high from the
// first instruction (input.cpp). Unconnected on unit 1.
constexpr int PIN_ENC_PWR = 18;
// Power latch (D003, D014, D025): HOLD high keeps the 3.3 V rail on. Latch not fitted yet (2026-12-08).
constexpr int PIN_HOLD = 26;
#else
// Old breadboard bench pins (before D024).
constexpr int PIN_EPD_SCK = 18, PIN_EPD_MOSI = 19, PIN_EPD_CS = 17;
constexpr int PIN_EPD_DC = 20, PIN_EPD_RST = 21, PIN_EPD_BUSY = 22;
constexpr int PIN_RTC_SDA = 6, PIN_RTC_SCL = 7;
constexpr int PIN_ENC_A = 10, PIN_ENC_B = 11, PIN_ENC_SW = 12;
constexpr int PIN_ACTION = 13, PIN_BACK = 14;
constexpr int PIN_HOLD = 15;
constexpr int PIN_ENC_PWR = 16;  // unused on this bench
#endif
constexpr int SCREEN_W = 400, SCREEN_H = 300;
constexpr uint8_t SCREEN_ROTATION = 2;  // panel sits upside down in the wedge (T002)

constexpr int PIN_VBUS_SENSE = 24;  // Pico 2: high while USB power is present
constexpr int PIN_VSYS_ADC = 29;    // Pico 2: VSYS / 3

// Timing.
// Idle time before standby: Settings > Standby after (D045, settings.h), default 2 min.
// Q56: a power cut right after a refresh greys the panel a little each time (2 to 13% over 20
// cycles). With 0.5 s or more between them it stays white (panel_cycle_test, 2026-12-31); 1 s has margin.
// Battery: about 1 s more at ~19 mA for each clock minute.
constexpr uint32_t PANEL_SETTLE_MS = 1000;
constexpr uint32_t LATCH_OFF_WAIT_MS = 5000;  // latch switch-off takes ~2 to 3 s (D014)
// A boot with no visible wake this soon after the switch-off mark is a reboot during that
// switch-off (rtc.h). Switch-off takes 0.1 to 3 s depending on R1/C1 (T037).
constexpr int32_t LATCH_REBOOT_WINDOW_S = 2;  // 0.9.53: 4 s refused real taps right after switch-off
// Buttons (0.9.24): a press counts on the first low sample; the button is released only
// after its pin has read high for this long. The Action microswitch chatters (low/high
// every 1 to 3 ms) for the whole press, so a steady-low debounce lost most presses
// (2026-12-17 capture: 8 of about 31). No stray lows were seen at rest in any capture.
constexpr uint32_t RELEASE_MS = 30;
constexpr uint32_t DIAL_HOLD_MS = 800;        // dial hold = Home (D006); T006 may tune
constexpr uint32_t ACTION_HOLD_MS = 5000;     // Action button hold = standby (D027)
constexpr int ENC_STEPS_PER_DETENT = 4;       // measured on the carrier 2026-12-08: 4 per detent, rest state CLK=DT=1
// Measured on the carrier 2026-12-08: clockwise gives negative counts with A = CLK, B = DT.
constexpr bool ENC_CW_IS_NEGATIVE = true;

// USB: keep HOLD high while USB power is present so serial debugging stays up
// (context/wiring.md, "Flashing with the latch fitted"). No effect on battery life.
constexpr bool STAY_ON_WITH_USB = true;

// Refresh policy (D015). Menus and RNG results: partial refresh, with a full refresh
// after this many partials in a row. 0 = never.
constexpr uint32_t UI_PARTIALS_BEFORE_FULL = 20;  // D027 (Q20)

}  // namespace cfg
