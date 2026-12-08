// pin_scan: carrier bring-up check with only the Pico (and USB) fitted.
// For every user GPIO it reports:
//   GND?   reads low with the internal pull-up on: tied to ground (short or strong pull-down)
//   3V3?   still reads high while the Pico drives it low: shorted to 3V3
//   pairs  pins that follow each other when one is driven low: connected or shorted together
// It also scans I2C1 (GP14 SDA, GP15 SCL, D024) and reads the DS3231 time if found.
// Read the results against D024/D025 in the planning repo. Nothing is driven high, and a
// pin is only driven low for 200 us, so a short cannot heat anything.
// Pins skipped: GP23 (SMPS mode), GP24 (VBUS sense), GP25 (LED), GP29 (VSYS/3): Pico-internal.
#include <Wire.h>

static const uint8_t PINS[] = {0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,26,27,28};
static const int N = sizeof(PINS);

static const char* role(uint8_t p) {  // D024 + D025 carrier pin map
  switch (p) {
    case 0: return "EPD BUSY"; case 1: return "EPD CS"; case 2: return "EPD SCK";
    case 3: return "EPD MOSI"; case 4: return "EPD DC"; case 5: return "EPD RST";
    case 13: return "Back"; case 14: return "RTC SDA"; case 15: return "RTC SCL";
    case 19: return "Enc SW"; case 20: return "Enc DT"; case 21: return "Enc CLK";
    case 22: return "Generate"; case 26: return "HOLD"; case 28: return "SHIM 34 (batt sense)";
    default: return "-";
  }
}

static void allPullup() {
  for (int i = 0; i < N; i++) pinMode(PINS[i], INPUT_PULLUP);
  delay(5);
}

static bool tiedGnd[30], pulledUp[30];

static void scan() {
  Serial.println("\n==== pin_scan ====");
  pinMode(24, INPUT);
  analogReadResolution(12);
  int raw = analogRead(A3);
  Serial.printf("VBUS sense GP24 = %d, VSYS raw %d ~ %.2f V\n", digitalRead(24), raw, raw * 3.0f * 3.3f / 4095.0f);

  allPullup();
  for (int i = 0; i < N; i++) tiedGnd[PINS[i]] = (digitalRead(PINS[i]) == LOW);

  // Short to 3V3: drive the pin low for 200 us and read it back. A pin shorted to 3V3 still
  // reads high (the 2 mA driver loses). Brief and current-limited, so harmless. (A pull-down
  // based test is unreliable on the RP2350: erratum E9 makes floating pins read high.)
  for (int i = 0; i < N; i++) {
    uint8_t p = PINS[i];
    if (tiedGnd[p]) { pulledUp[p] = false; continue; }
    gpio_set_drive_strength(p, GPIO_DRIVE_STRENGTH_2MA);
    pinMode(p, OUTPUT); digitalWrite(p, LOW); delayMicroseconds(200);
    pulledUp[p] = gpio_get(p);
    pinMode(p, INPUT_PULLUP);
  }

  Serial.println("pin  role                  GND?  3V3?  follows when driven low");
  int problems = 0;
  for (int i = 0; i < N; i++) {
    uint8_t p = PINS[i];
    Serial.printf("GP%-2d %-21s %-5s %-5s", p, role(p), tiedGnd[p] ? "YES" : "no", pulledUp[p] ? "yes" : "no");
    if (!tiedGnd[p]) {
      allPullup();
      pinMode(p, OUTPUT); digitalWrite(p, LOW); delayMicroseconds(200);
      for (int j = 0; j < N; j++) {
        uint8_t q = PINS[j];
        if (q == p || tiedGnd[q]) continue;
        if (digitalRead(q) == LOW) { Serial.printf(" GP%d", q); problems++; }
      }
      pinMode(p, INPUT_PULLUP);
    }
    if (tiedGnd[p]) problems++;
    Serial.println();
  }

  Serial.print("I2C1 devices:");
  Wire1.setSDA(14); Wire1.setSCL(15); Wire1.begin();
  bool rtc = false;
  for (uint8_t a = 1; a < 127; a++) {
    Wire1.beginTransmission(a);
    if (Wire1.endTransmission() == 0) { Serial.printf(" 0x%02X", a); if (a == 0x68) rtc = true; }
  }
  Serial.println(rtc ? "" : "  (no DS3231 at 0x68)");
  if (rtc) {
    uint8_t b[7];
    Wire1.beginTransmission(0x68); Wire1.write(0); Wire1.endTransmission(false);
    Wire1.requestFrom(0x68, 7);
    for (int i = 0; i < 7; i++) b[i] = Wire1.read();
    auto bcd = [](uint8_t v) { return (v >> 4) * 10 + (v & 15); };
    Serial.printf("DS3231 UTC 20%02d-%02d-%02d %02d:%02d:%02d\n", bcd(b[6]), bcd(b[5] & 0x1F), bcd(b[4]),
                  bcd(b[2] & 0x3F), bcd(b[1]), bcd(b[0] & 0x7F));
  }
  Wire1.end();
  Serial.printf("pin-to-pin hits + ground ties: %d\n", problems);
}

void setup() {
  Serial.begin(115200);
  uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 5000) {}
}

void loop() {
  scan();
  delay(5000);
}
