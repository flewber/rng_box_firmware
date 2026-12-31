// panel_off_test (bench tool, carrier pins, Q56): why does unit 2's panel turn grey after an update?
// Same settings as border_test (T016), one numbered test at a time, at the pace of the person watching.
//   Tests 1 to 7: the 3.3 V supply stays on. Action = next, Back = repeat.
//   Tests 8 to 15: the latch really cuts the power after the update. Watch, then
//   Action = wake and go on, Back (hold 1 s) = wake and repeat.
// Each test: fast full refresh, 2 s, one partial refresh, then the panel is switched off as named.
// The test number survives the power cut in the RTC's unused alarm 2 registers (no flash writes);
// rng_box sets those registers again itself.
#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <GxEPD2_BW.h>
#include <Fonts/FreeSansBold24pt7b.h>
#include <Fonts/FreeMonoBold12pt7b.h>
#include "hardware/gpio.h"

constexpr int PIN_CS = 1, PIN_DC = 4, PIN_RST = 5, PIN_BUSY = 0, PIN_SCK = 2, PIN_MOSI = 3;
constexpr int PIN_HOLD = 26, PIN_BACK = 13, PIN_ACT = 22, W = 400, H = 300;
constexpr uint8_t RTC = 0x68, MAGIC = 0x5A;

enum Off { SLEEP, SLEEP_LATE, WAIT_SLEEP, NO_SLEEP, FULL_ONLY };
struct Test { uint8_t border; Off off; bool cut; const char *a, *b; };
const Test TESTS[] = {
  {0x01, SLEEP, false, "border 0x01", "as rng_box does"},
  {0x05, SLEEP, false, "border 0x05", "LUT1 + bit 2"},
  {0x03, SLEEP, false, "border 0x03", "LUT3"},
  {0x80, SLEEP, false, "border 0x80", "VCOM"},
  {0xC0, SLEEP, false, "border 0xC0", "high-Z"},
  {0x00, SLEEP, false, "border 0x00", "LUT0"},
  {0x01, SLEEP_LATE, false, "border 0x01", "panel supply on 1.5 s"},
  {0x01, SLEEP, true, "border 0x01", "as rng_box does"},
  {0x01, WAIT_SLEEP, true, "border 0x01", "wait 5 s, then cut"},
  {0x01, NO_SLEEP, true, "border 0x01", "panel off, no sleep"},
  {0x01, FULL_ONLY, true, "border 0x01", "full refresh only"},
  {0x05, SLEEP, true, "border 0x05", "LUT1 + bit 2"},
  {0x80, SLEEP, true, "border 0x80", "VCOM"},
  {0xC0, SLEEP, true, "border 0xC0", "high-Z"},
  {0x03, SLEEP, true, "border 0x03", "LUT3"},
};
constexpr int N = sizeof TESTS / sizeof TESTS[0];

GxEPD2_420_GDEY042T81 epd(PIN_CS, PIN_DC, PIN_RST, PIN_BUSY);
GFXcanvas1 before(W, H), after(W, H);

__attribute__((constructor(101))) static void early_hold() {  // take HOLD before the core starts
  gpio_init(PIN_HOLD); gpio_set_dir(PIN_HOLD, GPIO_OUT); gpio_put(PIN_HOLD, 1);
}

int rtc_get(uint8_t reg) {
  Wire1.beginTransmission(RTC); Wire1.write(reg);
  if (Wire1.endTransmission(false) != 0 || Wire1.requestFrom(RTC, (uint8_t)1) != 1) return -1;
  return Wire1.read();
}
void rtc_put(uint8_t reg, uint8_t v) { Wire1.beginTransmission(RTC); Wire1.write(reg); Wire1.write(v); Wire1.endTransmission(); }
void rtc_quiet() {  // no alarm may hold the latch on
  for (uint8_t reg : {0x0E, 0x0F}) { int v = rtc_get(reg); if (v >= 0) rtc_put(reg, v & ~0x03); }
}
void save(int step) { rtc_put(0x0B, step); rtc_put(0x0C, MAGIC); }

void render(GFXcanvas1& c, int i, bool second) {
  const Test& t = TESTS[i];
  c.setRotation(2); c.fillScreen(1); c.setTextColor(0);
  c.drawRect(4, 4, W - 8, H - 8, 0);
  c.setFont(&FreeSansBold24pt7b); c.setTextSize(2); c.setCursor(20, 92); c.print(i + 1);
  c.setTextSize(1); c.setFont(&FreeMonoBold12pt7b);
  c.setCursor(150, 50); c.printf("of %d", N);
  c.setCursor(150, 84); c.print(t.cut ? "POWER CUT" : "power stays on");
  c.setCursor(20, 136); c.print(t.a);
  c.setCursor(20, 164); c.print(t.b);
  c.fillRect(second ? 220 : 20, 184, 150, 40, 0);  // the block moves in the partial refresh
  c.setCursor(20, 252); c.print("Action: next");
  c.setCursor(20, 280); c.print(t.cut ? "Back (hold): repeat" : "Back: repeat");
}

void raw(uint8_t cmd, uint8_t d) {
  SPI.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE0));
  digitalWrite(PIN_DC, LOW); digitalWrite(PIN_CS, LOW); SPI.transfer(cmd);
  digitalWrite(PIN_DC, HIGH); SPI.transfer(d); digitalWrite(PIN_CS, HIGH);
  SPI.endTransaction();
}

void run(int i) {
  const Test& t = TESTS[i];
  Serial.printf("test %d: %s, %s, %s\n", i + 1, t.a, t.b, t.cut ? "power cut" : "power on");
  render(before, i, false); render(after, i, true);
  epd.init(0, false, 2, false);
  epd.selectFastFullUpdate(true);  // 0xF7 hangs (T001)
  epd.writeImageForFullRefresh((t.off == FULL_ONLY ? after : before).getBuffer(), 0, 0, W, H);
  epd.refresh(false);
  if (t.off != FULL_ONLY) {
    epd.hibernate(); delay(2000);
    epd.init(0, false, 2, false);
    epd.writeImageToPrevious(before.getBuffer(), 0, 0, W, H);
    epd.writeImage(after.getBuffer(), 0, 0, W, H);
    raw(0x3C, t.border);  // after the writes: the driver's own init runs lazily
    const uint32_t t0 = millis();
    epd.refresh(0, 0, W, H);
    Serial.printf("  partial %lu ms\n", millis() - t0);
  }
  if (t.off == SLEEP_LATE) delay(1500);
  if (t.off == NO_SLEEP) epd.powerOff(); else epd.hibernate();
  if (t.off == WAIT_SLEEP) delay(5000);
  if (!t.cut) return;
  rtc_quiet(); Serial.println("  HOLD low"); Serial.flush();
  digitalWrite(PIN_HOLD, LOW); delay(6000);  // normally the power is gone within about 2 s
  digitalWrite(PIN_HOLD, HIGH);
  Serial.println("  STILL ON: the latch did not cut the power"); digitalWrite(LED_BUILTIN, HIGH);
}

int step_now = 0;
void done() {
  before.setRotation(2); before.fillScreen(1); before.setTextColor(0); before.setFont(&FreeSansBold24pt7b); before.setTextSize(1);
  before.setCursor(20, 130); before.print("All tests done"); before.setFont(&FreeMonoBold12pt7b); before.setCursor(20, 180); before.print("Action: start again");
  epd.init(0, false, 2, false); epd.selectFastFullUpdate(true);
  epd.writeImageForFullRefresh(before.getBuffer(), 0, 0, W, H); epd.refresh(false); epd.hibernate();
}
void show() { save(step_now); if (step_now < N) run(step_now); else done(); }

void setup() {
  pinMode(PIN_HOLD, OUTPUT); digitalWrite(PIN_HOLD, HIGH);
  pinMode(PIN_BACK, INPUT_PULLUP); pinMode(PIN_ACT, INPUT_PULLUP); pinMode(LED_BUILTIN, OUTPUT);
  delay(5);
  const bool back = digitalRead(PIN_BACK) == LOW;
  SPI.setSCK(PIN_SCK); SPI.setTX(PIN_MOSI);
  Wire1.setSDA(14); Wire1.setSCL(15); Wire1.begin();
  Serial.begin(115200);
  rtc_quiet();
  if (rtc_get(0x0C) == MAGIC) {
    step_now = min(rtc_get(0x0B), N);
    if (!back) step_now = step_now >= N ? 0 : step_now + 1;  // woken by Action: next test
  }
  while (digitalRead(PIN_BACK) == LOW || digitalRead(PIN_ACT) == LOW) delay(10);
  show();
}

void loop() {
  if (digitalRead(PIN_ACT) == LOW) { step_now = step_now >= N ? 0 : step_now + 1; }
  else if (digitalRead(PIN_BACK) != LOW) { delay(5); return; }
  digitalWrite(LED_BUILTIN, LOW);
  for (uint32_t up = millis(); millis() - up < 50;) { if (digitalRead(PIN_ACT) == LOW || digitalRead(PIN_BACK) == LOW) up = millis(); }  // the Action switch chatters
  show();
}
