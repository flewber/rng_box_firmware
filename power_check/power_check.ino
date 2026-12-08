// power_check: carrier bring-up for the LiPo SHIM and battery, USB serial only.
// Once a second: VBUS sense (GP24), VSYS (GP29, onboard /3 divider) and GP28 (SHIM pin 34,
// raw and as if it were also a /3 divider: unconfirmed, planning Q8). Pins are only read.
// Keeps the last 600 readings in RAM (runs on battery with USB unplugged): send "d" to dump.
#include <Arduino.h>
#include <bench_clear.h>  // hold Generate 5 s: clear the screen to white

static float adcVolts(int pin, int samples = 64) {
  uint32_t sum = 0;
  for (int i = 0; i < samples; i++) sum += analogRead(pin);
  return sum / (float)samples * 3.3f / 4095.0f;
}

void setup() {
  Serial.begin(115200);
  for (uint32_t t0 = millis(); !Serial && millis() - t0 < 5000;) delay(10);
  analogReadResolution(12);
  pinMode(24, INPUT);
  Serial.println("\n=== power_check ===");
}

struct Rec { uint32_t s; uint8_t vbus; float vsys, g28; };
static Rec logbuf[600];
static uint32_t nrec = 0;

void loop() {
  while (Serial.available()) {
    if (Serial.read() == 'd') {
      uint32_t n = nrec < 600 ? nrec : 600;
      Serial.printf("DUMP %lu\n", (unsigned long)n);
      for (uint32_t i = nrec - n; i < nrec; i++) {
        const Rec& r = logbuf[i % 600];
        Serial.printf("%7lu s  VBUS %d  VSYS %.3f V  GP28 %.3f V\n", (unsigned long)r.s, r.vbus, r.vsys, r.g28);
      }
      Serial.println("END");
    }
  }
  float vsys = adcVolts(A3) * 3.0f;
  float g28 = adcVolts(A2);
  logbuf[nrec++ % 600] = {millis() / 1000, (uint8_t)digitalRead(24), vsys, g28};
  Serial.printf("%7lu s  VBUS %d  VSYS %.3f V  GP28 %.3f V (x3 = %.3f V)\n",
                (unsigned long)(millis() / 1000), digitalRead(24), vsys, g28, g28 * 3.0f);
  delay(1000);
}
