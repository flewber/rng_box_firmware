// panel_off_test (bench tool, carrier pins, Q56): why does unit 2's panel turn grey after an update?
// Same settings as border_test (T016), one numbered test at a time, at the pace of the person watching.
//   Stick click = next, Back = repeat, Action = start again at 1. When a test has cut the power the
//   same buttons wake the box: hold Back or Action about 1 s, a tap too short to be read counts as next.
// ROUND 1 (2026-12-31, unit 2): power on, border 0x01 0x05 0x03 0x80 0xC0 fine, 0x00 and "supply on 1.5 s"
//   a faint grey border, as on unit 1 (T016). Power cut: the whole panel greys whatever the border
//   setting, with a 5 s wait, without sleep, and after a full refresh only. So the cut itself does it.
// ROUND 2 (2026-12-31, unit 2): lines low or floating: fine, power on and cut, fast and slow fall. Lines as
//   rng_box left them (high): the whole panel greys, fast and slow fall. Fixed in rng_box 1.0.1.
//   The question was: what about the cut? The panel's signal lines (low, or floating), or how fast 3.3 V falls
//   ("slow fall": the Pico goes dormant first, so it drains the rail far more slowly).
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
#include "hardware/clocks.h"
#include "hardware/pll.h"
#include "hardware/watchdog.h"
#include "hardware/xosc.h"

constexpr int PIN_CS = 1, PIN_DC = 4, PIN_RST = 5, PIN_BUSY = 0, PIN_SCK = 2, PIN_MOSI = 3;
constexpr int PIN_HOLD = 26, PIN_BACK = 13, PIN_ACT = 22, PIN_SW = 19, PIN_ENC_PWR = 18, W = 400, H = 300;
constexpr uint8_t RTC = 0x68, MAGIC = 0x5C;

constexpr int ROUND = 2;
enum Lines { AS_IS, RST_LOW, ALL_LOW, FLOAT };
enum Off { SLEEP, SLEEP_LATE, WAIT_SLEEP, NO_SLEEP, FULL_ONLY };
struct Test { uint8_t border; Off off; bool cut; const char *a, *b; Lines lines = AS_IS; bool slow = false; };
const Test ROUND1[] = {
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
const Test ROUND2[] = {
  {0x01, SLEEP, false, "reset line low", "", RST_LOW},
  {0x01, SLEEP, false, "all lines low", "", ALL_LOW},
  {0x01, SLEEP, false, "all lines floating", "", FLOAT},
  {0x01, SLEEP, true, "as rng_box does", "fast fall"},
  {0x01, SLEEP, true, "all lines low", "fast fall", ALL_LOW},
  {0x01, SLEEP, true, "all lines floating", "fast fall", FLOAT},
  {0x01, SLEEP, true, "as rng_box does", "slow fall", AS_IS, true},
  {0x01, SLEEP, true, "all lines low", "slow fall", ALL_LOW, true},
  {0x01, SLEEP, true, "all lines floating", "slow fall", FLOAT, true},
};
const Test* const TESTS = ROUND == 1 ? ROUND1 : ROUND2;
constexpr int N = ROUND == 1 ? sizeof ROUND1 / sizeof(Test) : sizeof ROUND2 / sizeof(Test);

GxEPD2_420_GDEY042T81 epd(PIN_CS, PIN_DC, PIN_RST, PIN_BUSY);
GFXcanvas1 before(W, H), after(W, H);

__attribute__((constructor(101))) static void early_hold() {  // take HOLD before the core starts
  gpio_init(PIN_HOLD); gpio_set_dir(PIN_HOLD, GPIO_OUT); gpio_put(PIN_HOLD, 1);
  gpio_init(PIN_ENC_PWR); gpio_set_dir(PIN_ENC_PWR, GPIO_OUT); gpio_put(PIN_ENC_PWR, 1);  // dial pull-ups (D053)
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
  c.setCursor(20, 252); c.print("Stick: next  Back: repeat");
  c.setCursor(20, 280); c.print("Action: start at 1");
}

void raw(uint8_t cmd, uint8_t d) {
  SPI.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE0));
  digitalWrite(PIN_DC, LOW); digitalWrite(PIN_CS, LOW); SPI.transfer(cmd);
  digitalWrite(PIN_DC, HIGH); SPI.transfer(d); digitalWrite(PIN_CS, HIGH);
  SPI.endTransaction();
}

void set_lines(Lines l) {
  if (l == AS_IS) return;
  if (l != RST_LOW) SPI.end();
  for (int pin : {PIN_RST, PIN_CS, PIN_DC, PIN_SCK, PIN_MOSI}) {
    if (l == RST_LOW && pin != PIN_RST) continue;
    gpio_init(pin); gpio_disable_pulls(pin);           // now a floating input
    if (l != FLOAT) { gpio_put(pin, 0); gpio_set_dir(pin, GPIO_OUT); }
  }
}
void take_lines() {  // back to normal for the next update
  SPI.end();
  for (int pin : {PIN_RST, PIN_CS, PIN_DC}) { pinMode(pin, OUTPUT); digitalWrite(pin, HIGH); }
  SPI.setSCK(PIN_SCK); SPI.setTX(PIN_MOSI); SPI.begin();
}

void sleep_until_cut() {  // HOLD is low: stop the clocks and wait for the latch
  Serial.end(); delay(50);
  noInterrupts();
  gpio_set_dormant_irq_enabled(PIN_BACK, GPIO_IRQ_LEVEL_LOW, true);  // way out if the latch fails
  clock_configure(clk_ref, CLOCKS_CLK_REF_CTRL_SRC_VALUE_XOSC_CLKSRC, 0, XOSC_HZ, XOSC_HZ);
  clock_configure(clk_sys, CLOCKS_CLK_SYS_CTRL_SRC_VALUE_CLK_REF, 0, XOSC_HZ, XOSC_HZ);
  clock_stop(clk_usb); clock_stop(clk_adc); clock_stop(clk_peri);
  pll_deinit(pll_sys); pll_deinit(pll_usb);
  xosc_dormant();
  watchdog_reboot(0, 0, 10);
  for (;;) tight_loop_contents();
}

void run(int i) {
  const Test& t = TESTS[i];
  Serial.printf("test %d: %s, %s, %s\n", i + 1, t.a, t.b, t.cut ? "power cut" : "power on");
  render(before, i, false); render(after, i, true);
  take_lines();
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
  set_lines(t.lines);
  if (!t.cut) return;
  rtc_quiet(); Serial.println("  HOLD low"); Serial.flush();
  digitalWrite(PIN_HOLD, LOW);
  if (t.slow) sleep_until_cut();
  delay(6000);  // normally the power is gone within about 2 s
  digitalWrite(PIN_HOLD, HIGH);
  Serial.println("  STILL ON: the latch did not cut the power"); digitalWrite(LED_BUILTIN, HIGH);
}

int step_now = 0;
bool low(int pin) { return digitalRead(pin) == LOW; }
void wait_released() {  // the Action switch chatters: wait for 50 ms of quiet
  for (uint32_t t = millis(); millis() - t < 50;) if (low(PIN_ACT) || low(PIN_BACK) || low(PIN_SW)) t = millis();
}
void done() {
  before.setRotation(2); before.fillScreen(1); before.setTextColor(0); before.setFont(&FreeSansBold24pt7b); before.setTextSize(1);
  before.setCursor(20, 130); before.print("All tests done"); before.setFont(&FreeMonoBold12pt7b); before.setCursor(20, 180); before.print("Action: start again");
  take_lines(); epd.init(0, false, 2, false); epd.selectFastFullUpdate(true);
  epd.writeImageForFullRefresh(before.getBuffer(), 0, 0, W, H); epd.refresh(false); epd.hibernate();
}
void show() { save(step_now); if (step_now < N) run(step_now); else done(); }

void setup() {
  pinMode(PIN_HOLD, OUTPUT); digitalWrite(PIN_HOLD, HIGH);
  pinMode(PIN_ENC_PWR, OUTPUT); digitalWrite(PIN_ENC_PWR, HIGH);
  for (int pin : {PIN_BACK, PIN_ACT, PIN_SW}) pinMode(pin, INPUT_PULLUP);
  pinMode(LED_BUILTIN, OUTPUT);
  delay(5);
  const bool back = low(PIN_BACK), act = low(PIN_ACT);
  SPI.setSCK(PIN_SCK); SPI.setTX(PIN_MOSI);
  Wire1.setSDA(14); Wire1.setSCL(15); Wire1.begin();
  Serial.begin(115200);
  rtc_quiet();
  if (rtc_get(0x0C) == MAGIC) {
    step_now = min(rtc_get(0x0B), N);
    if (act) step_now = 0;
    else if (!back) step_now = step_now >= N ? 0 : step_now + 1;  // woken by the stick: next test
  }
  wait_released();
  show();
}

void loop() {
  if (low(PIN_ACT)) step_now = 0;
  else if (low(PIN_SW)) step_now = step_now >= N ? 0 : step_now + 1;
  else if (!low(PIN_BACK)) { delay(5); return; }
  digitalWrite(LED_BUILTIN, LOW);
  wait_released();
  show();
}
