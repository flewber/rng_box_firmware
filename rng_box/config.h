// RNG box firmware: pins, timings and build-wide constants.
// Pins follow the planning repo's context/integration-plan.md section 2. Do not change a
// pin here without a decision there.
#pragma once
#include <Arduino.h>

namespace cfg {

constexpr const char* FW_VERSION = "0.1.0-skeleton";

// Display (SPI0), Waveshare 4.2in V2, SSD1683 (D004).
constexpr int PIN_EPD_SCK = 18, PIN_EPD_MOSI = 19, PIN_EPD_CS = 17;
constexpr int PIN_EPD_DC = 20, PIN_EPD_RST = 21, PIN_EPD_BUSY = 22;
constexpr int SCREEN_W = 400, SCREEN_H = 300;
constexpr uint8_t SCREEN_ROTATION = 2;  // panel sits upside down in the wedge (T002)

// DS3231 on I2C1. SQW goes to the latch GATE only, never to a Pico pin.
constexpr int PIN_RTC_SDA = 6, PIN_RTC_SCL = 7;

// Inputs, all active low with internal pull-ups (no external pull-up on a wake line).
constexpr int PIN_ENC_A = 10, PIN_ENC_B = 11, PIN_ENC_SW = 12;
constexpr int PIN_GENERATE = 13, PIN_BACK = 14;

// Power latch (D003, D014): HOLD high keeps the 3.3 V rail on.
constexpr int PIN_HOLD = 15;
constexpr int PIN_VBUS_SENSE = 24;  // Pico 2: high while USB power is present
constexpr int PIN_VSYS_ADC = 29;    // Pico 2: VSYS / 3

// Timing.
constexpr uint32_t IDLE_STANDBY_MS = 10UL * 60UL * 1000UL;  // D006: 10 min, all screens but Life
constexpr uint32_t LATCH_OFF_WAIT_MS = 5000;  // latch switch-off takes ~2 to 3 s (D014)
constexpr uint32_t DEBOUNCE_MS = 20;          // T006 may tune
constexpr uint32_t DIAL_HOLD_MS = 800;        // dial hold = Home (D006); T006 may tune
constexpr int ENC_STEPS_PER_DETENT = 4;       // KY-040 is usually 4; T006 confirms on the bench

// USB: keep HOLD high while USB power is present so serial debugging stays up
// (context/wiring.md, "Flashing with the latch fitted"). No effect on battery life.
constexpr bool STAY_ON_WITH_USB = true;

// Refresh policy (D015). Menus and RNG results: partial refresh, with a full refresh
// after this many partials in a row. 0 = never (provisional, Q20).
constexpr uint32_t UI_PARTIALS_BEFORE_FULL = 0;

}  // namespace cfg
