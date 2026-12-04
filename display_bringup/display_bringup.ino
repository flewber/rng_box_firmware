// RNG box: display bring-up for the Waveshare 4.2in V2 (SSD1683) on a Pico 2.
// Board: "Raspberry Pi Pico 2" (arduino-pico core by Earle Philhower).
// Libraries: GxEPD2 (Jean-Marc Zingg) + Adafruit GFX (installed with it).
// Test 1: full refresh. Test 2: 10 partial refreshes of a counter.
#include <SPI.h>
#include <GxEPD2_BW.h>
#include <Fonts/FreeMonoBold18pt7b.h>

// Pins (see wiring.md): CS=GP17, DC=GP20, RST=GP21, BUSY=GP22, SCK=GP18, DIN=GP19
GxEPD2_BW<GxEPD2_420_GDEY042T81, GxEPD2_420_GDEY042T81::HEIGHT>
  display(GxEPD2_420_GDEY042T81(/*CS=*/17, /*DC=*/20, /*RST=*/21, /*BUSY=*/22));

void drawFull() {
  display.setFullWindow();
  display.firstPage();
  do {
    display.fillScreen(GxEPD_WHITE);
    display.drawRect(0, 0, display.width(), display.height(), GxEPD_BLACK);
    display.setCursor(20, 60);
    display.print("RNG box");
    display.setCursor(20, 110);
    display.print("full refresh OK");
  } while (display.nextPage());
}

void drawCounter(int n) {
  const int x = 20, y = 160, w = 360, h = 60;   // partial window
  display.setPartialWindow(x, y, w, h);
  display.firstPage();
  do {
    display.fillScreen(GxEPD_WHITE);
    display.setCursor(x, y + 45);
    display.print("partial #");
    display.print(n);
  } while (display.nextPage());
}

void setup() {
  Serial.begin(115200);
  SPI.setSCK(18);
  SPI.setTX(19);
  // 2 ms reset pulse is what GxEPD2 recommends for Waveshare boards with the reset circuit
  display.init(115200, true, 2, false);
  display.setRotation(0);                      // 400 x 300 landscape
  display.setFont(&FreeMonoBold18pt7b);
  display.setTextColor(GxEPD_BLACK);

  uint32_t t = millis();
  drawFull();
  Serial.printf("full refresh: %lu ms\n", millis() - t);

  for (int i = 1; i <= 10; i++) {
    t = millis();
    drawCounter(i);
    Serial.printf("partial %d: %lu ms\n", i, millis() - t);
    delay(1000);
  }
  display.hibernate();                         // deep sleep; image stays on the panel
  Serial.println("done, panel hibernated");
}

void loop() {}
