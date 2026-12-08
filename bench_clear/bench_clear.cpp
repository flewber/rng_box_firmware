// bench_clear: see bench_clear.h.
#include <Arduino.h>
#include <SPI.h>
#include <GxEPD2_BW.h>
#include "bench_clear.h"

#ifndef RNG_BENCH
static const int BC_GEN = 22, BC_CS = 1, BC_DC = 4, BC_RST = 5, BC_BUSY = 0, BC_SCK = 2, BC_MOSI = 3;
#else
static const int BC_GEN = 13, BC_CS = 17, BC_DC = 20, BC_RST = 21, BC_BUSY = 22, BC_SCK = 18, BC_MOSI = 19;
#endif

static volatile uint32_t clears = 0;
uint32_t bench_clear_count() { return clears; }

static void clear_screen() {
  // Runs on core 1 without pausing core 0, so USB serial stays up. Test sketches that use
  // the display are idle by the time anyone holds Generate for 5 s; if one is mid-refresh,
  // the reset pulse in init() wins and the panel ends up cleared anyway.
  Serial.println("bench_clear: clearing screen");
  SPI.end();
  SPI.setSCK(BC_SCK);
  SPI.setTX(BC_MOSI);
  GxEPD2_420_GDEY042T81 epd(BC_CS, BC_DC, BC_RST, BC_BUSY);
  epd.init(0, true, 2, false);     // full init with a reset pulse, whatever state the panel was in
  epd.selectFastFullUpdate(true);  // the normal full refresh (0xF7) hangs on this panel (display_raw)
  uint32_t t = millis();
  epd.clearScreen(0xFF);           // white, full refresh (GxEPD2 gives up on BUSY after its timeout)
  epd.hibernate();                 // panel off: safe for storage
  clears++;
  Serial.printf("bench_clear: done in %lu ms, panel asleep\n", (unsigned long)(millis() - t));
}

void setup1() {
  pinMode(BC_GEN, INPUT_PULLUP);
  delay(3000);  // let the sketch's Serial wait finish so this line is seen
  Serial.printf("bench_clear: ready, hold Generate (GP%d) %lu s to clear the screen\n", BC_GEN,
                (unsigned long)(BENCH_CLEAR_HOLD_MS / 1000));
}

void loop1() {
  static uint32_t low_since = 0;
  static bool armed = true;
  bool pressed = digitalRead(BC_GEN) == LOW;
  uint32_t now = millis();
  if (!pressed) { low_since = 0; armed = true; }
  else if (!low_since) { low_since = now ? now : 1; Serial.println("bench_clear: Generate down"); }
  else if (armed && now - low_since >= BENCH_CLEAR_HOLD_MS) {
    armed = false;  // once per hold
    clear_screen();
  }
  delay(20);
}
