// input_check: carrier bring-up for the dial and buttons (D024 pins), USB serial only.
// Internal pull-ups, active low. Prints every raw change (no debounce, so contact bounce
// shows up as extra lines) and decodes the KY-040 quadrature into a step count.
// Pins: ENC CLK GP21, ENC DT GP20, ENC SW GP19, Generate GP22, Back GP13.
// Gift carrier (unit 2): the KY-040 + comes from GP18 (D053), and HOLD (GP26, D025) is driven
// high so the latch keeps the board on with no button or jumper held (needed to test Back).
#include <Arduino.h>
#include <bench_clear.h>  // hold Generate 5 s: clear the screen to white

struct In { uint8_t pin; const char* name; };
static const In INS[] = {{21, "CLK"}, {20, "DT"}, {19, "SW"}, {22, "GEN"}, {13, "BACK"}};
static const int N = sizeof(INS) / sizeof(INS[0]);

static uint8_t last[N];
static uint8_t qlast = 0;
static long steps = 0;     // quarter steps; a KY-040 detent is usually 4
static long bad = 0;       // impossible quadrature jumps (both lines changed at once)

static uint8_t quad() { return (digitalRead(21) << 1) | digitalRead(20); }

void setup() {
  pinMode(26, OUTPUT); digitalWrite(26, HIGH);  // HOLD: keep the latch on
  pinMode(18, OUTPUT); digitalWrite(18, HIGH);  // encoder power (D053)
  Serial.begin(115200);
  for (uint32_t t0 = millis(); !Serial && millis() - t0 < 5000;) delay(10);
  for (int i = 0; i < N; i++) { pinMode(INS[i].pin, INPUT_PULLUP); }
  delay(5);
  for (int i = 0; i < N; i++) last[i] = digitalRead(INS[i].pin);
  qlast = quad();
  Serial.println("\n=== input_check === (1 = released / high, 0 = pressed / low)");
}

void loop() {
  static uint32_t lastReport = 0;
  bool changed = false;
  uint8_t q = quad();
  if (q != qlast) {
    // Gray-code table: +1 / -1 for a valid step, 2 for an invalid double change
    static const int8_t T[16] = {0, -1, 1, 2, 1, 0, 2, -1, -1, 2, 0, 1, 2, 1, -1, 0};
    int8_t d = T[(qlast << 2) | q];
    if (d == 2) bad++; else steps += d;
    qlast = q;
  }
  for (int i = 0; i < N; i++) {
    uint8_t v = digitalRead(INS[i].pin);
    if (v != last[i]) { last[i] = v; changed = true; }
  }
  if (changed && millis() - lastReport >= 2) {
    lastReport = millis();
    Serial.printf("%8lu ms  CLK %d DT %d SW %d GEN %d BACK %d  steps %ld (detents ~%ld) bad %ld\n",
                  (unsigned long)millis(), last[0], last[1], last[2], last[3], last[4], steps, steps / 4, bad);
  }
}
