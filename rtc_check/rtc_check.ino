// RNG box T003 bench tool: DS3231 check over I2C1 (carrier, D024: SDA GP14, SCL GP15;
// -DRNG_BENCH: old breadboard SDA GP6, SCL GP7).
// Scans the bus, reports the oscillator-stop flag, prints time and temperature every
// second, and the alarm flag. Serial commands (newline terminated):
//   S<unix seconds>  set the time (UTC) and clear the oscillator-stop flag
//   A                arm: INTCN=1, BBSQW=1, A2IE=1, Alarm 2 every minute at :00, EN32kHz=0
//   C                clear the Alarm 2 flag (releases SQW)
//   K                keep the alarm flag set when it fires (for the coin-cell test)
// Optional: jumper SQW to GP16 (pin 21) to watch the INT pin (internal pull-up here).
#include <Wire.h>
#include <time.h>
#include <bench_clear.h>  // hold Generate 5 s: clear the screen to white

#ifndef RNG_BENCH
constexpr int PIN_SDA = 14, PIN_SCL = 15, PIN_SQW_PROBE = 16;  // GP16 is unused on the carrier
#else
constexpr int PIN_SDA = 6, PIN_SCL = 7, PIN_SQW_PROBE = 16;
#endif
constexpr uint8_t RTC = 0x68;
bool autoClear = true;

uint8_t bcd2bin(uint8_t v) { return (v >> 4) * 10 + (v & 0x0F); }
uint8_t bin2bcd(uint8_t v) { return ((v / 10) << 4) | (v % 10); }

bool readRegs(uint8_t reg, uint8_t* buf, uint8_t n) {
  Wire1.beginTransmission(RTC); Wire1.write(reg);
  if (Wire1.endTransmission(false) != 0) return false;
  if (Wire1.requestFrom(RTC, n) != n) return false;
  for (uint8_t i = 0; i < n; i++) buf[i] = Wire1.read();
  return true;
}
bool writeRegs(uint8_t reg, const uint8_t* buf, uint8_t n) {
  Wire1.beginTransmission(RTC); Wire1.write(reg);
  for (uint8_t i = 0; i < n; i++) Wire1.write(buf[i]);
  return Wire1.endTransmission() == 0;
}
uint8_t readReg(uint8_t reg) { uint8_t v = 0xFF; readRegs(reg, &v, 1); return v; }
void writeReg(uint8_t reg, uint8_t v) { writeRegs(reg, &v, 1); }

void setTime(time_t t) {
  struct tm tm; gmtime_r(&t, &tm);
  uint8_t r[7] = {bin2bcd(tm.tm_sec), bin2bcd(tm.tm_min), bin2bcd(tm.tm_hour),  // 24 h
                  bin2bcd(tm.tm_wday + 1), bin2bcd(tm.tm_mday), bin2bcd(tm.tm_mon + 1),
                  bin2bcd(tm.tm_year % 100)};
  if (tm.tm_year >= 200) r[5] |= 0x80;  // century bit for 2100+
  writeRegs(0x00, r, 7);
  writeReg(0x0F, readReg(0x0F) & ~0x80);  // clear OSF
  Serial.printf("time set to %lld\n", (long long)t);
}

void arm() {
  uint8_t a2[3] = {0x80, 0x80, 0x80};  // A2M2..A2M4 set: once per minute at seconds = 00
  writeRegs(0x0B, a2, 3);
  writeReg(0x0E, 0x46);                    // EOSC=0, BBSQW=1, INTCN=1, A2IE=1, A1IE=0
  writeReg(0x0F, readReg(0x0F) & ~0x0B);   // EN32kHz=0, clear A2F and A1F
  Serial.printf("armed: control 0x%02X, status 0x%02X\n", readReg(0x0E), readReg(0x0F));
}

void scan() {
  Serial.print("I2C1 devices:");
  for (uint8_t a = 1; a < 127; a++) {
    Wire1.beginTransmission(a);
    if (Wire1.endTransmission() == 0) Serial.printf(" 0x%02X", a);
  }
  Serial.println();
}

void setup() {
  Serial.begin(115200);
  for (uint32_t t0 = millis(); !Serial && millis() - t0 < 5000;) delay(10);
  delay(300);
  pinMode(PIN_SQW_PROBE, INPUT_PULLUP);
  Wire1.setSDA(PIN_SDA); Wire1.setSCL(PIN_SCL); Wire1.setClock(100000); Wire1.begin();
  Serial.println("\n=== rtc_check ===");
  scan();
  uint8_t ctl = readReg(0x0E), st = readReg(0x0F);
  Serial.printf("control 0x%02X, status 0x%02X: OSF=%d (1 = oscillator stopped since last set), A2F=%d, BBSQW=%d, INTCN=%d, A2IE=%d\n",
                ctl, st, st >> 7, (st >> 1) & 1, (ctl >> 6) & 1, (ctl >> 2) & 1, (ctl >> 1) & 1);
}

void loop() {
  static String line;
  while (Serial.available()) {
    char c = Serial.read();
    if (c != '\n' && c != '\r') { line += c; continue; }
    if (line.startsWith("S")) setTime((time_t)atoll(line.c_str() + 1));
    else if (line == "A") arm();
    else if (line == "C") { writeReg(0x0F, readReg(0x0F) & ~0x02); Serial.println("A2F cleared"); }
    else if (line == "K") { autoClear = false; Serial.println("alarm flag will stay set"); }
    line = "";
  }
  static uint8_t lastSec = 0xFF;
  uint8_t r[7];
  if (!readRegs(0x00, r, 7)) { Serial.println("I2C read failed"); delay(1000); return; }
  if (r[0] == lastSec) { delay(20); return; }
  lastSec = r[0];
  uint8_t st = readReg(0x0F), t[2]; readRegs(0x11, t, 2);
  Serial.printf("20%02u-%02u-%02u %02u:%02u:%02u UTC  %.2f C  A2F=%d  SQW(GP16)=%d\n",
                bcd2bin(r[6]), bcd2bin(r[5] & 0x1F), bcd2bin(r[4]), bcd2bin(r[2] & 0x3F),
                bcd2bin(r[1]), bcd2bin(r[0] & 0x7F), (int8_t)t[0] + (t[1] >> 6) * 0.25f,
                (st >> 1) & 1, digitalRead(PIN_SQW_PROBE));
  if ((st & 0x02) && autoClear) {
    Serial.println("  ALARM 2 fired");
    writeReg(0x0F, st & ~0x02);
  }
}
