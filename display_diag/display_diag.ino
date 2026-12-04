// RNG box bench tool: why is the display blank? Probes BUSY by hand, then runs
// GxEPD2 with its diagnostic serial output on. Output over USB serial.
#include <SPI.h>
#include <GxEPD2_BW.h>

constexpr int PIN_CS = 17, PIN_DC = 20, PIN_RST = 21, PIN_BUSY = 22;
constexpr int PIN_SCK = 18, PIN_MOSI = 19;
constexpr int PIN_BENCH_VCC = 16;  // TEMPORARY bench power, see hello_display

GxEPD2_BW<GxEPD2_420_GDEY042T81, GxEPD2_420_GDEY042T81::HEIGHT>
  display(GxEPD2_420_GDEY042T81(PIN_CS, PIN_DC, PIN_RST, PIN_BUSY));

int busyFloat() {  // reads BUSY with pull-up on and off; differing = floating
  pinMode(PIN_BUSY, INPUT_PULLUP); delay(2); int a = digitalRead(PIN_BUSY);
  pinMode(PIN_BUSY, INPUT);        delay(2); int b = digitalRead(PIN_BUSY);
  Serial.printf("  BUSY pull-up:%d  no-pull:%d%s\n", a, b, a != b ? "  (floating?)" : "");
  return b;
}

void watchBusy(const char* what, uint32_t ms) {
  uint32_t t0 = millis(); int last = digitalRead(PIN_BUSY);
  Serial.printf("  %s: BUSY starts %d\n", what, last);
  while (millis() - t0 < ms) {
    int v = digitalRead(PIN_BUSY);
    if (v != last) { Serial.printf("    t=%lu ms BUSY -> %d\n", millis() - t0, v); last = v; }
  }
  Serial.printf("  %s: BUSY ends %d\n", what, last);
}

void cmd(uint8_t c) {
  SPI.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE0));
  digitalWrite(PIN_DC, LOW); digitalWrite(PIN_CS, LOW);
  SPI.transfer(c);
  digitalWrite(PIN_CS, HIGH); digitalWrite(PIN_DC, HIGH);
  SPI.endTransaction();
}

void setup() {
  Serial.begin(115200);
  for (uint32_t t0 = millis(); !Serial && millis() - t0 < 8000;) delay(10);
  delay(500);
  Serial.println("\n=== display_diag ===");

  pinMode(PIN_CS, OUTPUT); digitalWrite(PIN_CS, HIGH);
  pinMode(PIN_DC, OUTPUT); digitalWrite(PIN_DC, HIGH);
  pinMode(PIN_RST, OUTPUT); digitalWrite(PIN_RST, HIGH);
  pinMode(PIN_BENCH_VCC, INPUT);  // display VCC is on pin 36 now; leave GP16 high-Z
  delay(300);
  Serial.println("1-2. display powered from pin 36:");
  busyFloat();
  Serial.printf("  GP16 (high-Z) reads %d (1 = something still ties it to VCC)\n", digitalRead(PIN_BENCH_VCC));

  Serial.println("3. hardware reset pulse:");
  pinMode(PIN_BUSY, INPUT);
  digitalWrite(PIN_RST, LOW); delay(10); digitalWrite(PIN_RST, HIGH);
  watchBusy("after RST", 200);

  Serial.println("4. software reset command 0x12:");
  SPI.setSCK(PIN_SCK); SPI.setTX(PIN_MOSI); SPI.begin();
  cmd(0x12);
  watchBusy("after 0x12", 500);
  SPI.end();

  Serial.println("5. GxEPD2 full refresh with driver diagnostics:");
  SPI.setSCK(PIN_SCK); SPI.setTX(PIN_MOSI);
  display.epd2.selectSPI(SPI, SPISettings(4000000, MSBFIRST, SPI_MODE0));  // 4 MHz: long jumpers
  display.init(115200, true, 10, false);
  display.epd2.selectFastFullUpdate(true);  // 0xD7; normal full (0xF7) hangs BUSY on this panel, see display_raw
  uint32_t t = millis();
  display.setFullWindow();
  display.firstPage();
  do {
    display.fillScreen(GxEPD_WHITE);
    display.fillRect(0, 0, 200, 300, GxEPD_BLACK);  // left half black
  } while (display.nextPage());
  Serial.printf("  full refresh took %lu ms (driver expects ~1200)\n", millis() - t);

  Serial.println("6. after the refresh: is the controller still powered and alive?");
  busyFloat();
  digitalWrite(PIN_RST, LOW); delay(10); digitalWrite(PIN_RST, HIGH);
  watchBusy("after RST", 200);

  Serial.println("7. partial refresh of a small box (lower power than full):");
  display.init(115200, false, 10, false);
  t = millis();
  display.setPartialWindow(200, 100, 160, 100);
  display.firstPage();
  do { display.fillScreen(GxEPD_BLACK); } while (display.nextPage());
  Serial.printf("  partial refresh took %lu ms (driver expects ~400)\n", millis() - t);
  busyFloat();
  display.hibernate();
  Serial.println("=== done ===");
}

void loop() {}
