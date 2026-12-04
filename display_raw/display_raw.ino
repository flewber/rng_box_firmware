// RNG box bench tool: drive the SSD1683 with raw commands (no GxEPD2) and time BUSY
// for each update mode with a long timeout, to find which update sequence hangs.
// Output over USB serial.
#include <SPI.h>

constexpr int PIN_CS = 17, PIN_DC = 20, PIN_RST = 21, PIN_BUSY = 22;
constexpr int PIN_SCK = 18, PIN_MOSI = 19;
constexpr int W = 400, H = 300;

void cmd(uint8_t c) {
  digitalWrite(PIN_DC, LOW); digitalWrite(PIN_CS, LOW);
  SPI.transfer(c);
  digitalWrite(PIN_CS, HIGH); digitalWrite(PIN_DC, HIGH);
}
void data(uint8_t d) {
  digitalWrite(PIN_CS, LOW); SPI.transfer(d); digitalWrite(PIN_CS, HIGH);
}

// Returns ms until BUSY went low, or -1 on timeout. Logs every edge.
long waitBusy(const char* what, uint32_t timeout_ms) {
  uint32_t t0 = millis(); int last = digitalRead(PIN_BUSY), edges = 0;
  while (millis() - t0 < timeout_ms) {
    int v = digitalRead(PIN_BUSY);
    if (v != last) { if (++edges <= 8) Serial.printf("    t=%lu ms BUSY -> %d\n", millis() - t0, v); last = v; }
    if (v == 0 && millis() - t0 > 2) { Serial.printf("  %s: done in %lu ms\n", what, millis() - t0); return millis() - t0; }
  }
  Serial.printf("  %s: BUSY still high after %lu ms\n", what, timeout_ms);
  return -1;
}

void hwReset() { digitalWrite(PIN_RST, LOW); delay(10); digitalWrite(PIN_RST, HIGH); delay(10); waitBusy("reset", 500); }

void init() {
  hwReset();
  cmd(0x12); waitBusy("SWRESET", 500);
  cmd(0x01); data(0x2B); data(0x01); data(0x00);  // 300 gates
  cmd(0x3C); data(0x01);                          // border
  cmd(0x18); data(0x80);                          // internal temp sensor
  cmd(0x11); data(0x03);                          // x+, y+
  cmd(0x44); data(0x00); data(W / 8 - 1);
  cmd(0x45); data(0x00); data(0x00); data((H - 1) & 0xFF); data((H - 1) >> 8);
}

void fill(uint8_t ram, bool stripes) {  // ram 0x24 (new) or 0x26 (old)
  cmd(0x4E); data(0x00); cmd(0x4F); data(0x00); data(0x00);
  cmd(ram);
  for (int y = 0; y < H; y++)
    for (int x = 0; x < W / 8; x++)
      data(stripes && ((y / 50) & 1) ? 0x00 : 0xFF);  // 0x00 = black bands
}

void update(const char* name, uint8_t mode, uint8_t ctl1, bool fastTemp, uint32_t timeout) {
  Serial.printf("%s (0x22=0x%02X):\n", name, mode);
  cmd(0x21); data(ctl1); data(0x00);
  if (fastTemp) { cmd(0x1A); data(0x6E); }
  cmd(0x22); data(mode); cmd(0x20);
  waitBusy(name, timeout);
}

void setup() {
  Serial.begin(115200);
  for (uint32_t t0 = millis(); !Serial && millis() - t0 < 8000;) delay(10);
  delay(500);
  Serial.println("\n=== display_raw ===");
  pinMode(PIN_CS, OUTPUT); digitalWrite(PIN_CS, HIGH);
  pinMode(PIN_DC, OUTPUT); digitalWrite(PIN_DC, HIGH);
  pinMode(PIN_RST, OUTPUT); digitalWrite(PIN_RST, HIGH);
  pinMode(PIN_BUSY, INPUT);
  pinMode(16, INPUT);  // old bench-power pin, keep high-Z
  SPI.setSCK(PIN_SCK); SPI.setTX(PIN_MOSI); SPI.begin();
  SPI.beginTransaction(SPISettings(2000000, MSBFIRST, SPI_MODE0));

  Serial.println("A. power on only (0xE0):");
  init(); cmd(0x22); data(0xE0); cmd(0x20); waitBusy("power on", 5000);

  Serial.println("B. fast full refresh, black bands (temp forced, 0xD7):");
  init(); fill(0x24, true); fill(0x26, false);
  update("fast full", 0xD7, 0x40, true, 60000);
  delay(2000);

  Serial.println("C. normal full refresh, all white (0xF7, reads temp sensor):");
  init(); fill(0x24, false); fill(0x26, false);
  update("normal full", 0xF7, 0x40, false, 60000);
  delay(2000);

  Serial.println("D. partial refresh, black bands (0xFC):");
  init(); fill(0x24, true); fill(0x26, false);
  update("partial", 0xFC, 0x00, false, 60000);

  Serial.println("E. deep sleep");
  cmd(0x22); data(0x83); cmd(0x20); waitBusy("power off", 5000);
  cmd(0x10); data(0x01);
  SPI.endTransaction();
  Serial.println("=== done ===");
}

void loop() {}
