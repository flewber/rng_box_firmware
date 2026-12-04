// RNG box T002: partial refresh after the SSD1683 has lost its RAM.
// The device powers off between minutes, so the controller forgets the frame on screen.
// Fix under test: re-render the previous (deterministic) frame into the old-frame RAM
// (0x26), the new frame into 0x24, then a partial refresh.
//
// Phase 1 (runs after flashing): 60 cycles, each wiping the controller RAM with deep
// sleep mode 2 (0x10 = 0x03, RAM not retained) plus a hardware reset. Then 3 control
// cycles that skip the old-frame write: if the RAM really was wiped, these garble.
// Phase 2 (real power cuts): every later boot draws the next frame. Unplug USB, wait
// 5 s, plug back in. Frames 73 and 74 are controls (no old-frame restore), frame 75 is a
// full refresh to clean up after them.
// Result 2026-12-04: phase 1 controls looked clean, so mode 2 did NOT wipe the RAM
// (inference) and phase 1 proves little. Phase 1 is now off; phase 2 is the real test. The frame counter is kept in flash: BENCH TOOL ONLY, the real
// firmware never writes flash on routine wakes.
#include <SPI.h>
#include <EEPROM.h>
#include <GxEPD2_BW.h>
#include <Fonts/FreeSansBold24pt7b.h>
#include <Fonts/FreeMonoBold12pt7b.h>

constexpr int PIN_CS = 17, PIN_DC = 20, PIN_RST = 21, PIN_BUSY = 22;
constexpr int PIN_SCK = 18, PIN_MOSI = 19;
constexpr int W = 400, H = 300, CYCLES = 60, CONTROLS = 3;
constexpr bool RUN_PHASE1 = false;  // already run 2026-12-04; true to repeat it
constexpr uint32_t FIRST_COLD = CYCLES + CONTROLS + 1;  // frame 64, drawn by full refresh

// Tag text drawn into phase 2 frame n (must be reproducible to restore frame n - 1).
const char* coldTag(uint32_t n) {
  if (n == FIRST_COLD || n == 75) return "full";
  if (n == 73 || n == 74) return "cold-ctl";
  return "cold";
}

GxEPD2_BW<GxEPD2_420_GDEY042T81, GxEPD2_420_GDEY042T81::HEIGHT>
  display(GxEPD2_420_GDEY042T81(PIN_CS, PIN_DC, PIN_RST, PIN_BUSY));
GFXcanvas1 prevFrame(W, H), nextFrame(W, H);  // bit 1 = white, as in the panel RAM

// Frame n: a clock-like screen. Static parts (border, title, solid bar) must stay crisp;
// the time changes every frame; the checkerboard inverts every frame (worst case).
void render(GFXcanvas1& c, uint32_t n, const char* tag) {
  c.setRotation(2);  // panel sits upside down in the wedge
  c.fillScreen(1);
  c.drawRect(4, 4, W - 8, H - 8, 0);
  c.setTextColor(0);
  c.setFont(&FreeMonoBold12pt7b);
  c.setCursor(16, 32); c.print("T002 cold-boot partial");
  c.setFont(&FreeSansBold24pt7b); c.setTextSize(2);
  c.setCursor(16, 140); c.printf("%02lu:%02lu", (unsigned long)(12 + n / 60) % 24, (unsigned long)n % 60);
  c.setTextSize(1);
  c.setFont(&FreeMonoBold12pt7b);
  c.setCursor(16, 186); c.printf("frame %lu %s", (unsigned long)n, tag);
  for (int y = 0; y < 80; y += 8)
    for (int x = 0; x < 160; x += 8)
      if (((x + y) / 8 + n) & 1) c.fillRect(16 + x, 204 + y, 8, 8, 0);
  c.fillRect(W - 70, 204, 50, 80, 0);
}

void rawCmd(uint8_t cmd, uint8_t d) {
  SPI.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE0));
  digitalWrite(PIN_DC, LOW); digitalWrite(PIN_CS, LOW); SPI.transfer(cmd);
  digitalWrite(PIN_DC, HIGH); SPI.transfer(d); digitalWrite(PIN_CS, HIGH);
  SPI.endTransaction();
}

void wipeController() {  // power off, deep sleep mode 2 (RAM lost), then reset via init
  display.powerOff();
  rawCmd(0x10, 0x03);
  delay(1000);
  display.init(0, false, 2, false);  // initial = false: allow partial refresh
}

// Draw frame n by partial refresh, with or without restoring the old-frame RAM.
void partialFrame(uint32_t n, const char* tag, const char* prevTag) {  // prevTag null: skip
  uint32_t t0 = millis();
  render(nextFrame, n, tag);
  if (prevTag) {
    render(prevFrame, n - 1, prevTag);  // must match the screen exactly
    display.epd2.writeImageToPrevious(prevFrame.getBuffer(), 0, 0, W, H);
  }
  display.epd2.writeImage(nextFrame.getBuffer(), 0, 0, W, H);
  uint32_t t1 = millis();
  display.epd2.refresh(0, 0, W, H);
  uint32_t t2 = millis();
  Serial.printf("frame %lu %s: render+SPI %lu ms, refresh %lu ms\n",
                (unsigned long)n, tag, t1 - t0, t2 - t1);
}

struct Saved { uint32_t magic, frame; };
uint32_t buildMagic() {  // changes with every build, so a fresh flash restarts phase 1
  uint32_t h = 2166136261u;
  for (const char* s = __DATE__ __TIME__; *s; s++) h = (h ^ *s) * 16777619u;
  return h;
}

void setup() {
  Serial.begin(115200);
  for (uint32_t t0 = millis(); !Serial && millis() - t0 < 3000;) delay(10);
  delay(200);
  SPI.setSCK(PIN_SCK); SPI.setTX(PIN_MOSI);
  display.init(0, false, 2, false);
  display.epd2.selectFastFullUpdate(true);  // normal full (0xF7) hangs on this panel (T001)

  EEPROM.begin(256);
  Saved s; EEPROM.get(0, s);
  if (s.magic == buildMagic() || !RUN_PHASE1) {
    if (s.magic != buildMagic()) {  // fresh flash with phase 1 off: start phase 2 cleanly
      render(nextFrame, FIRST_COLD, "full");
      display.epd2.writeImageForFullRefresh(nextFrame.getBuffer(), 0, 0, W, H);
      display.epd2.refresh(false);
      s = {buildMagic(), FIRST_COLD}; EEPROM.put(0, s); EEPROM.commit();
      display.hibernate();
      Serial.printf("\n=== phase 2 start: frame %lu full. Unplug USB, wait 5 s, plug back in. ===\n", (unsigned long)FIRST_COLD);
      return;
    }
    uint32_t n = s.frame + 1;
    const char* tag = coldTag(n);
    Serial.printf("\n=== cold_partial phase 2, real power cut, frame %lu %s ===\n", (unsigned long)n, tag);
    if (strcmp(tag, "full") == 0) {
      render(nextFrame, n, tag);
      display.epd2.writeImageForFullRefresh(nextFrame.getBuffer(), 0, 0, W, H);
      display.epd2.refresh(false);
    } else {
      partialFrame(n, tag, strcmp(tag, "cold-ctl") == 0 ? nullptr : coldTag(n - 1));
    }
    s.frame = n; EEPROM.put(0, s); EEPROM.commit();
    display.hibernate();
    Serial.println("done. Unplug USB, wait 5 s, plug back in for the next frame.");
    return;
  }

  Serial.println("\n=== cold_partial phase 1 ===");
  render(nextFrame, 0, "full");
  uint32_t t = millis();
  display.epd2.writeImageForFullRefresh(nextFrame.getBuffer(), 0, 0, W, H);
  display.epd2.refresh(false);
  Serial.printf("frame 0 full (fast) refresh: %lu ms\n", millis() - t);

  for (uint32_t n = 1; n <= CYCLES; n++) {
    wipeController();
    partialFrame(n, "ok", n == 1 ? "full" : "ok");
    delay(1500);
  }
  Serial.println("60 cycles done. Photo now; controls start in 20 s.");
  delay(20000);
  for (uint32_t n = CYCLES + 1; n <= CYCLES + CONTROLS; n++) {
    wipeController();
    partialFrame(n, "control", nullptr);
    delay(3000);
  }
  // Leave a clean known frame for phase 2.
  uint32_t n = CYCLES + CONTROLS + 1;
  wipeController();
  render(nextFrame, n, "full");
  display.epd2.writeImageForFullRefresh(nextFrame.getBuffer(), 0, 0, W, H);
  display.epd2.refresh(false);
  s = {buildMagic(), n}; EEPROM.put(0, s); EEPROM.commit();
  display.hibernate();
  Serial.printf("frame %lu full refresh. Phase 1 done.\n", (unsigned long)n);
  Serial.println("Phase 2: unplug USB, wait 5 s, plug back in. Repeat about 10 times.");
}

void loop() {}
