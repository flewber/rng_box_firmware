// panel_cycle_test (bench tool, carrier pins, Q56): grey that builds up over many partial refreshes
// and shutdowns. Each test runs by itself: clean the panel, then 20 cycles, then stop with
// the power on and a freshly driven white patch in the corner to compare the background with.
// SET 1 (2026-12-31, unit 2, brightness from photos against the clean patch; test 3's sign is the normal one):
//   lines low, refresh + shutdown 7 to 11% darker; lines floating, same, about 4% darker; refresh only,
//   power on, 2 to 5% lighter; shutdown only 0 to 3% lighter. So it takes a refresh AND a shutdown.
// SET 2 results (same day, gaps between the squares against the squares; about +4% is what refreshes with the
//   power on leave): floating, no wait -2% in one run and -13% in another; floating, 5 s after the refresh
//   +4%; floating, 3 s before it +3%; low, 5 s after +3%. So a wait on either side stops the build-up.
// SET 3: how short can the wait after the refresh be? Lines low, as in rng_box 1.0.1.
// SET 2 asked: is it the time between the refresh and the cut, or between power-on and the refresh?
// When a test has finished: stick click = next, Back = repeat, Action = start again at 1.
// The DS3231's alarm 1 wakes the box. Test and cycle number sit in its alarm 2 registers, which rng_box
// sets again itself; nothing is written to flash.
#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <GxEPD2_BW.h>
#include <Fonts/FreeSansBold24pt7b.h>
#include <Fonts/FreeMonoBold12pt7b.h>
#include "hardware/gpio.h"

constexpr int PIN_CS = 1, PIN_DC = 4, PIN_RST = 5, PIN_BUSY = 0, PIN_SCK = 2, PIN_MOSI = 3;
constexpr int PIN_HOLD = 26, PIN_BACK = 13, PIN_ACT = 22, PIN_SW = 19, PIN_ENC_PWR = 18, W = 400, H = 300;
constexpr int SET = 3;
constexpr int CYCLES = 20, PERIOD_S = SET == 1 ? 8 : 12;
constexpr uint8_t RTC = 0x68, MAGIC = 0x63;

struct Test { const char *a, *b; bool cut, floating, refresh; int wait_before = 0, wait_after = 0; };
const Test SET1[] = {
  {"lines LOW", "refresh + shutdown", true, false, true},
  {"lines FLOATING", "refresh + shutdown", true, true, true},
  {"power stays on", "refresh only", false, false, true},
  {"lines LOW", "shutdown only", true, false, false},
};
const Test SET2[] = {  // waits in ms
  {"FLOATING, no wait", "refresh + shutdown", true, true, true},
  {"FLOATING", "wait 5 s, then cut", true, true, true, 0, 5000},
  {"FLOATING", "wait 3 s, then draw", true, true, true, 3000, 0},
  {"LOW", "wait 5 s, then cut", true, false, true, 0, 5000},
};
const Test SET3[] = {
  {"LOW, wait 0.5 s", "refresh, wait, cut", true, false, true, 0, 500},
  {"LOW, wait 1 s", "refresh, wait, cut", true, false, true, 0, 1000},
  {"LOW, wait 1.5 s", "refresh, wait, cut", true, false, true, 0, 1500},
  {"LOW, wait 2 s", "refresh, wait, cut", true, false, true, 0, 2000},
  {"LOW, wait 3 s", "refresh, wait, cut", true, false, true, 0, 3000},
};
const Test* const TESTS = SET == 1 ? SET1 : SET == 2 ? SET2 : SET3;
constexpr int N = SET == 3 ? 5 : 4;
static_assert(sizeof SET1 / sizeof(Test) == 4 && sizeof SET2 / sizeof(Test) == 4 && sizeof SET3 / sizeof(Test) == 5);

GxEPD2_420_GDEY042T81 epd(PIN_CS, PIN_DC, PIN_RST, PIN_BUSY);
GFXcanvas1 before(W, H), after(W, H);
int odd_wakes = 0;        // times something other than the alarm woke the box during a test (up to 7)
int test = 0, cycle = 0;  // cycle = refreshes (or shutdowns) done so far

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
bool alarm_fired() { const int v = rtc_get(0x0F); return v >= 0 && (v & 1); }
void alarm_off() { rtc_put(0x0E, 0x44); rtc_put(0x0F, rtc_get(0x0F) & ~0x03); }  // INTCN, BBSQW, no alarms
int alarm_bcd = 0;
void alarm_set(int s) {
  const int now = rtc_get(0x00), t = ((now >> 4) * 10 + (now & 15) + s) % 60;
  alarm_bcd = (t / 10) << 4 | t % 10;
  rtc_put(0x07, alarm_bcd);                    // alarm 1 when the seconds match
  rtc_put(0x08, 0x80); rtc_put(0x09, 0x80); rtc_put(0x0A, 0x80);
  rtc_put(0x0F, rtc_get(0x0F) & ~0x03); rtc_put(0x0E, 0x45);
}
void alarm_in(int s) {  // read back: a lost write would leave the box off for good
  for (int i = 0; i < 5; i++) { alarm_set(s); if (rtc_get(0x0E) == 0x45 && rtc_get(0x07) == alarm_bcd) return; delay(5); }
}
void save() { rtc_put(0x0B, test); rtc_put(0x0D, odd_wakes << 5 | cycle); rtc_put(0x0C, MAGIC); }

void render(GFXcanvas1& c, int n, bool finished = false) {
  const Test& t = TESTS[test];
  c.setRotation(2); c.fillScreen(1); c.setTextColor(0); c.setTextWrap(false);
  c.setFont(&FreeSansBold24pt7b); c.setTextSize(1); c.setCursor(16, 48); c.printf("Test %d of %d", test + 1, N);
  c.setFont(&FreeMonoBold12pt7b);
  c.setCursor(16, 82); c.print(t.a);
  c.setCursor(16, 106); c.print(t.b);
  c.setCursor(16, 138);
  if (t.refresh) c.printf("refresh %d of %d", n, CYCLES); else c.printf("%d shutdowns", CYCLES);
  if (t.refresh) c.fillRect(16 + (n % 4) * 60, 154, 50, 50, 0);  // each place goes black, then white again
  if (!finished) return;
  c.setCursor(16, 236); c.printf("DONE  odd wakes %d", odd_wakes);
  c.setCursor(16, 262); c.print("Stick: next  Back: repeat");
  c.setCursor(16, 286); c.print("Action: start at 1");
}

void lines_release(bool floating) {
  for (int pin : {PIN_RST, PIN_CS, PIN_DC, PIN_SCK, PIN_MOSI}) {
    gpio_init(pin); gpio_disable_pulls(pin);
    if (!floating) { gpio_put(pin, 0); gpio_set_dir(pin, GPIO_OUT); }
  }
}
void panel_begin() {
  SPI.end();
  for (int pin : {PIN_RST, PIN_CS, PIN_DC}) { pinMode(pin, OUTPUT); digitalWrite(pin, HIGH); }
  SPI.setSCK(PIN_SCK); SPI.setTX(PIN_MOSI); SPI.begin();
  epd.init(0, false, 2, false); epd.selectFastFullUpdate(true);  // 0xF7 hangs (T001)
}
void full(GFXcanvas1& c) { rp2040.wdt_reset(); epd.writeImageForFullRefresh(c.getBuffer(), 0, 0, W, H); epd.refresh(false); }
void partial(GFXcanvas1& from, GFXcanvas1& to) {
  rp2040.wdt_reset();
  epd.writeImageToPrevious(from.getBuffer(), 0, 0, W, H); epd.writeImage(to.getBuffer(), 0, 0, W, H);
  epd.refresh(0, 0, W, H);
}

void start() {  // black, white, then the first frame: no grey left from the test before
  cycle = 0; odd_wakes = 0; save(); panel_begin();
  after.fillScreen(0); full(after); after.fillScreen(1); full(after);
  render(after, 0); full(after); epd.hibernate();
}

void finish() {  // done text, then drive a corner patch black and white again: a clean reference
  cycle = CYCLES; save(); panel_begin();
  const bool r = TESTS[test].refresh;
  render(before, r ? CYCLES : 0); render(after, r ? CYCLES : 0, true); partial(before, after); epd.hibernate();
  memcpy(before.getBuffer(), after.getBuffer(), W * H / 8);
  after.drawRect(278, 124, 112, 92, 0); after.setCursor(280, 116); after.print("CLEAN");
  after.fillRect(280, 126, 108, 88, 0);
  panel_begin(); partial(before, after); epd.hibernate();
  memcpy(before.getBuffer(), after.getBuffer(), W * H / 8);
  after.fillRect(280, 126, 108, 88, 1);
  panel_begin(); partial(before, after); epd.hibernate();
  Serial.printf("test %d done\n", test + 1);
}

extern String bus_note;
void say() {  // on USB: the boot report every 2 s
  static uint32_t at = 0;
  if (Serial && millis() - at > 2000) { at = millis(); Serial.printf("test %d cycle %d odd wakes %d | %s\n", test + 1, cycle, odd_wakes, bus_note.c_str()); }
}

void one_cycle() {
  const Test& t = TESTS[test];
  alarm_in(PERIOD_S);
  if (t.refresh) {
    delay(t.wait_before);
    render(before, cycle); render(after, cycle + 1);
    panel_begin(); partial(before, after); epd.hibernate();
  }
  cycle++; save();
  Serial.printf("test %d cycle %d\n", test + 1, cycle);
  rp2040.wdt_reset(); delay(t.wait_after); rp2040.wdt_reset();
  if (t.cut) {
    Serial.flush();
    lines_release(t.floating);
    digitalWrite(PIN_HOLD, LOW);
    for (int i = 0; i < 25; i++) { rp2040.wdt_reset(); delay(100); }  // no I2C while the power goes: see bus_recover
    // the latch cuts the power about 1.3 s later; the alarm turns it on again
  }
  while (!alarm_fired()) { rp2040.wdt_reset(); delay(20); say(); }
  digitalWrite(PIN_HOLD, HIGH);
  if (t.cut) digitalWrite(LED_BUILTIN, HIGH);  // still alive here: the latch did not cut the power
  alarm_off();
}

bool low(int pin) { return digitalRead(pin) == LOW; }
void wait_released() {  // the Action switch chatters: wait for 50 ms of quiet
  rp2040.wdt_reset();
  for (uint32_t t = millis(); millis() - t < 50;) if (low(PIN_ACT) || low(PIN_BACK) || low(PIN_SW)) { t = millis(); rp2040.wdt_reset(); }
}

// The DS3231 keeps running on its coin cell. If the 3.3 V rail goes away in the middle of a read, it can
// hold SDA low from then on and no longer answers. Up to 9 clocks and a stop free it.
String bus_note;
void bus_recover() {
  constexpr int SDA_PIN = 14, SCL_PIN = 15;
  pinMode(SDA_PIN, INPUT_PULLUP); pinMode(SCL_PIN, INPUT_PULLUP); delayMicroseconds(50);
  const bool sda = digitalRead(SDA_PIN), scl = digitalRead(SCL_PIN);
  int n = 0;
  auto pull = [](int pin, bool down) { if (down) { digitalWrite(pin, LOW); pinMode(pin, OUTPUT); digitalWrite(pin, LOW); } else pinMode(pin, INPUT_PULLUP); delayMicroseconds(10); };
  while (!digitalRead(SDA_PIN) && n < 9) { pull(SCL_PIN, true); pull(SCL_PIN, false); n++; }
  pull(SCL_PIN, true); pull(SDA_PIN, true); pull(SCL_PIN, false); pull(SDA_PIN, false);  // stop
  bus_note = String("at boot SDA ") + sda + " SCL " + scl + ", " + n + " clocks, then SDA " + digitalRead(SDA_PIN);
}

void setup() {
  rp2040.wdt_begin(8300);  // a hang restarts the box, and the test carries on
  pinMode(PIN_HOLD, OUTPUT); digitalWrite(PIN_HOLD, HIGH);
  pinMode(PIN_ENC_PWR, OUTPUT); digitalWrite(PIN_ENC_PWR, HIGH);
  for (int pin : {PIN_BACK, PIN_ACT, PIN_SW}) pinMode(pin, INPUT_PULLUP);
  pinMode(LED_BUILTIN, OUTPUT);
  bus_recover();
  Wire1.setSDA(14); Wire1.setSCL(15); Wire1.begin();
  Serial.begin(115200);
  bus_note += String(", RTC status ") + rtc_get(0x0F) + " control " + rtc_get(0x0E) + " step " + rtc_get(0x0B) + " magic " + rtc_get(0x0C);
  const bool by_alarm = alarm_fired(), resume = rtc_get(0x0C) == MAGIC;
  alarm_off();
  if (resume) {  // carry on with the same test, whatever woke the box
    test = min(rtc_get(0x0B), N - 1); const int v = rtc_get(0x0D);
    cycle = min(v & 31, CYCLES); odd_wakes = v >> 5;
    if (!by_alarm && odd_wakes < 7) odd_wakes++;
    wait_released();
  } else {  // first run after flashing: begin at test 1
    wait_released();
    start();
  }
}

void loop() {
  if (cycle < CYCLES) { one_cycle(); return; }
  finish();
  while (!low(PIN_ACT) && !low(PIN_BACK) && !low(PIN_SW)) { rp2040.wdt_reset(); delay(5); say(); }
  if (low(PIN_ACT)) test = 0; else if (low(PIN_SW)) test = (test + 1) % N;
  wait_released();
  start();
}
