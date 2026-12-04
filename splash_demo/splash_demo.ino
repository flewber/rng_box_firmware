// RNG box: startup splash shown once all modes are unlocked (D017).
// Alec's emblem (200 x 200, 1-bit, splash_demo/emblem.h) above the credit line.
// Regenerate the bitmap: tools/bitmap_to_header.py assets/alec-emblem-black-on-white.jpg splash_demo/emblem.h EMBLEM 200
#include <SPI.h>
#include <GxEPD2_BW.h>
#include <Fonts/FreeSansBold18pt7b.h>
#include "emblem.h"

constexpr int PIN_CS = 17, PIN_DC = 20, PIN_RST = 21, PIN_BUSY = 22;
constexpr int PIN_SCK = 18, PIN_MOSI = 19;
const char *CREDIT = "An Alec Creation";   // or "Created by Alec" (D017, Q16, pick one)

GxEPD2_BW<GxEPD2_420_GDEY042T81, GxEPD2_420_GDEY042T81::HEIGHT>
  display(GxEPD2_420_GDEY042T81(PIN_CS, PIN_DC, PIN_RST, PIN_BUSY));

void setup() {
  delay(200);                        // let the module's capacitors charge
  SPI.setSCK(PIN_SCK);
  SPI.setTX(PIN_MOSI);
  display.init(0, true, 2, false);
  display.epd2.selectFastFullUpdate(true);   // 0xF7 full refresh hangs on this panel
  display.setRotation(2);
  display.setTextColor(GxEPD_BLACK);
  display.setFont(&FreeSansBold18pt7b);

  int16_t bx, by; uint16_t bw, bh;
  display.getTextBounds(CREDIT, 0, 0, &bx, &by, &bw, &bh);

  display.setFullWindow();
  display.firstPage();
  do {
    display.fillScreen(GxEPD_WHITE);
    display.drawBitmap((display.width() - EMBLEM_W) / 2, 20, EMBLEM, EMBLEM_W, EMBLEM_H, GxEPD_BLACK);
    display.setCursor((display.width() - bw) / 2 - bx, 270);
    display.print(CREDIT);
  } while (display.nextPage());
  display.hibernate();
}

void loop() {}
