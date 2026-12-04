// RNG box: first light for the Waveshare 4.2in V2 (SSD1683) on a Pico 2.
// Full refresh with a title and a TRNG number, then 10 partial refreshes
// of a new TRNG number every 5 s, timings over USB serial, then hibernate.
#include <SPI.h>
#include <GxEPD2_BW.h>
#include <Fonts/FreeSansBold24pt7b.h>
#include <Fonts/FreeMonoBold12pt7b.h>

// Pins: context/integration-plan.md in rng_box_planning.
constexpr int PIN_CS = 17, PIN_DC = 20, PIN_RST = 21, PIN_BUSY = 22;
constexpr int PIN_SCK = 18, PIN_MOSI = 19;

// TEMPORARY BENCH HACK (2026-12-03): display VCC on GP16 (pin 21) because pin 36
// is not reachable without soldering. A GPIO is not a power rail; remove this
// once VCC moves to 3V3(OUT), pin 36.
constexpr int PIN_BENCH_VCC = 16;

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

  pinMode(PIN_BENCH_VCC, OUTPUT);
  gpio_set_drive_strength(PIN_BENCH_VCC, GPIO_DRIVE_STRENGTH_12MA);
  digitalWrite(PIN_BENCH_VCC, HIGH);
  delay(200);  // let the module's capacitors charge before talking to it

  SPI.setSCK(PIN_SCK);
  SPI.setTX(PIN_MOSI);
  display.init(0, true, 2, false);  // no GxEPD2 debug serial; 2 ms reset pulse
  display.setRotation(0);           // 400 x 300 landscape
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
    drawNumber(rp2040.hwrand32());
    display.setCursor(24, 270);
    display.print("no radio. ever.");
  } while (display.nextPage());
  Serial.printf("full refresh: %lu ms\n", millis() - t);

  for (int i = 1; i <= 10; i++) {
    delay(5000);
    uint32_t v = rp2040.hwrand32();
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
