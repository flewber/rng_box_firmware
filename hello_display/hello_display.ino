// RNG box: first light for the Waveshare 4.2in V2 (SSD1683) on a Pico 2.
// Full refresh with a title and a TRNG number, then 10 partial refreshes
// of a new TRNG number every 5 s, timings over USB serial, then hibernate.
#include <SPI.h>
#include <GxEPD2_BW.h>
#include <Fonts/FreeSansBold24pt7b.h>
#include <Fonts/FreeMonoBold12pt7b.h>
#include <trng.h>  // direct TRNG driver, D018
#include <bench_clear.h>  // hold Generate 5 s: clear the screen to white

// Pins: carrier perfboard, D024 in rng_box_planning. Define RNG_BENCH for the old breadboard.
#ifndef RNG_BENCH
constexpr int PIN_CS = 1, PIN_DC = 4, PIN_RST = 5, PIN_BUSY = 0;
constexpr int PIN_SCK = 2, PIN_MOSI = 3;
#else
constexpr int PIN_CS = 17, PIN_DC = 20, PIN_RST = 21, PIN_BUSY = 22;
constexpr int PIN_SCK = 18, PIN_MOSI = 19;
#endif

GxEPD2_BW<GxEPD2_420_GDEY042T81, GxEPD2_420_GDEY042T81::HEIGHT>
  display(GxEPD2_420_GDEY042T81(PIN_CS, PIN_DC, PIN_RST, PIN_BUSY));

// Partial window: x and width must be multiples of 8.
constexpr int WX = 16, WY = 150, WW = 368, WH = 70;

void drawNumber(uint32_t v) {
  display.setFont(&FreeSansBold24pt7b);
  display.fillRect(WX, WY, WW, WH, GxEPD_WHITE);
  display.setCursor(WX + 8, WY + 52);
  display.printf("0x%08lX", (unsigned long)v);
}

void setup() {
  Serial.begin(115200);
  for (uint32_t t0 = millis(); !Serial && millis() - t0 < 4000;) delay(10);

  delay(200);  // display VCC is 3V3(OUT), pin 36; let the module's capacitors charge

  SPI.setSCK(PIN_SCK);
  SPI.setTX(PIN_MOSI);
  display.init(0, true, 2, false);  // no GxEPD2 debug serial; 2 ms reset pulse
  // Fast full refresh (0x22 = 0xD7, the GxEPD2 default) is required: the normal full
  // refresh (0xF7) never releases BUSY on this panel (display_raw, 2026-12-04).
  display.epd2.selectFastFullUpdate(true);
  display.setRotation(2);           // 400 x 300 landscape, flipped 180 for how the panel sits in the wedge
  display.setTextColor(GxEPD_BLACK);

  uint32_t t = millis();
  display.setFullWindow();
  display.firstPage();
  do {
    display.fillScreen(GxEPD_WHITE);
    display.drawRect(4, 4, display.width() - 8, display.height() - 8, GxEPD_BLACK);
    display.setFont(&FreeSansBold24pt7b);
    display.setCursor(24, 70);
    display.print("RNG box");
    display.setFont(&FreeMonoBold12pt7b);
    display.setCursor(24, 110);
    display.print("hello from the TRNG:");
    drawNumber(trng_u32());
    display.setCursor(24, 270);
    display.print("no radio. ever.");
  } while (display.nextPage());
  Serial.printf("full refresh: %lu ms\n", millis() - t);

  for (int i = 1; i <= 10; i++) {
    delay(5000);
    uint32_t v = trng_u32();
    t = millis();
    display.setPartialWindow(WX, WY, WW, WH);
    display.firstPage();
    do { drawNumber(v); } while (display.nextPage());
    Serial.printf("partial %d: 0x%08lX in %lu ms\n", i, (unsigned long)v, millis() - t);
  }
  display.hibernate();
  Serial.println("done, panel hibernated");
}

void loop() {}
