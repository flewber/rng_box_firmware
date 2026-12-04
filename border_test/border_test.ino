// RNG box T016 bench tool: which border waveform (SSD1683 register 0x3C) stops the
// faint grey border that fades in after a partial refresh?
// For each candidate: one fast full refresh with the GxEPD2 default (0x01), then 3
// partial refreshes with the candidate, each followed by power off, like the real
// device. The screen names the candidate and step; watch the strip outside the drawn
// border for about 3 s after each update.
// Run 1 (2026-12-04): ghost only with 0x00; none with 0x01 when powered off at once.
// Run 2 (CONFIRM_POWER_ON): 0x01 only, alternating "power left on 1.5 s after the
// partial" (as in T002 phase 1) with "power off at once", to test whether the ghost
// comes from the analog supply staying on.
// 0x3C bits: [7:6] 00 follow LUT, 01 fixed level, 10 VCOM, 11 high-Z;
//            [5:4] fixed level (00 VSS, 01 VSH1, 10 VSL, 11 VSH2); [1:0] LUT number.
#include <SPI.h>
#include <GxEPD2_BW.h>
#include <Fonts/FreeSansBold24pt7b.h>
#include <Fonts/FreeMonoBold12pt7b.h>

constexpr int PIN_CS = 17, PIN_DC = 20, PIN_RST = 21, PIN_BUSY = 22;
constexpr int PIN_SCK = 18, PIN_MOSI = 19;
constexpr int W = 400, H = 300, PARTIALS = 3;
constexpr bool CONFIRM_POWER_ON = true;

struct Candidate { uint8_t value; const char* name; };
const Candidate CONFIRM[] = {
  {0x01, "A: power on 1.5 s"},
  {0x01, "B: power off at once"},
};
const Candidate SWEEP[] = {
  {0x01, "LUT1 (GxEPD2 now)"},
  {0x05, "LUT1, bit2 (Waveshare)"},
  {0x03, "LUT3"},
  {0x80, "VCOM"},
  {0xC0, "high-Z"},
  {0x00, "LUT0"},
};
const Candidate* CANDIDATES = CONFIRM_POWER_ON ? CONFIRM : SWEEP;
const int N_CAND = CONFIRM_POWER_ON ? 2 : sizeof SWEEP / sizeof SWEEP[0];

GxEPD2_BW<GxEPD2_420_GDEY042T81, GxEPD2_420_GDEY042T81::HEIGHT>
  display(GxEPD2_420_GDEY042T81(PIN_CS, PIN_DC, PIN_RST, PIN_BUSY));
GFXcanvas1 prevFrame(W, H), nextFrame(W, H);  // bit 1 = white, as in the panel RAM

void render(GFXcanvas1& c, int cand, int step) {  // step 0 = full refresh
  c.setRotation(2);
  c.fillScreen(1);
  c.drawRect(4, 4, W - 8, H - 8, 0);
  c.setTextColor(0);
  c.setFont(&FreeMonoBold12pt7b);
  c.setCursor(16, 32); c.printf("T016 border %d of %d", cand + 1, N_CAND);
  c.setFont(&FreeSansBold24pt7b); c.setTextSize(2);
  c.setCursor(16, 130); c.printf("0x%02X", CANDIDATES[cand].value);
  c.setTextSize(1);
  c.setFont(&FreeMonoBold12pt7b);
  c.setCursor(16, 176); c.print(CANDIDATES[cand].name);
  c.setCursor(16, 216);
  if (step == 0) c.print("full refresh (0x01)"); else c.printf("partial %d of %d", step, PARTIALS);
  c.fillRect(16 + step * 40, 240, 30, 40, 0);  // moves each step so something changes
}

void rawCmd(uint8_t cmd, uint8_t d) {
  SPI.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE0));
  digitalWrite(PIN_DC, LOW); digitalWrite(PIN_CS, LOW); SPI.transfer(cmd);
  digitalWrite(PIN_DC, HIGH); SPI.transfer(d); digitalWrite(PIN_CS, HIGH);
  SPI.endTransaction();
}

void setup() {
  Serial.begin(115200);
  for (uint32_t t0 = millis(); !Serial && millis() - t0 < 3000;) delay(10);
  SPI.setSCK(PIN_SCK); SPI.setTX(PIN_MOSI);
  Serial.println("\n=== border_test ===");
  for (int round = 0; round < (CONFIRM_POWER_ON ? 2 : 1); round++)
  for (int cand = 0; cand < N_CAND; cand++) {
    display.init(0, false, 2, false);
    display.epd2.selectFastFullUpdate(true);
    render(nextFrame, cand, 0);
    display.epd2.writeImageForFullRefresh(nextFrame.getBuffer(), 0, 0, W, H);  // sets 0x3C = 0x01
    display.epd2.refresh(false);
    display.hibernate();
    Serial.printf("candidate 0x%02X %s: full refresh\n", CANDIDATES[cand].value, CANDIDATES[cand].name);
    delay(4000);
    for (int step = 1; step <= PARTIALS; step++) {
      display.init(0, false, 2, false);  // like a wake: reset, GxEPD2 sets 0x3C = 0x01
      render(prevFrame, cand, step - 1);
      render(nextFrame, cand, step);
      display.epd2.writeImageToPrevious(prevFrame.getBuffer(), 0, 0, W, H);
      display.epd2.writeImage(nextFrame.getBuffer(), 0, 0, W, H);
      rawCmd(0x3C, CANDIDATES[cand].value);  // after the writes: GxEPD2 init runs lazily
      display.epd2.refresh(0, 0, W, H);
      if (CONFIRM_POWER_ON && cand == 0) delay(1500);  // analog supply still on (0xFC)
      display.hibernate();  // power off + deep sleep, like the real device
      Serial.printf("  partial %d\n", step);
      delay(4000);
    }
  }
  Serial.println("=== done ===");
}

void loop() {}
