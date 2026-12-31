#include "power.h"
#include "display.h"
#include "settings.h"
#include "config.h"

static uint32_t hold_us = 0;

void power_hold() {
  digitalWrite(cfg::PIN_HOLD, HIGH);  // level first: the early sample may already hold it
  pinMode(cfg::PIN_HOLD, OUTPUT);
  digitalWrite(cfg::PIN_HOLD, HIGH);
  hold_us = micros();
}

uint32_t power_hold_us() { return hold_us; }

bool power_usb_present() {
  pinMode(cfg::PIN_VBUS_SENSE, INPUT);
  return digitalRead(cfg::PIN_VBUS_SENSE) == HIGH;
}

float power_vsys_volts() {
  analogReadResolution(12);
  analogRead(cfg::PIN_VSYS_ADC);  // discard: the first read after a channel switch can be low
  delayMicroseconds(50);          // (the VSYS divider is high impedance)
  uint32_t sum = 0;
  for (int i = 0; i < 64; i++) sum += analogRead(cfg::PIN_VSYS_ADC);
  return sum / 64.0f * 3.3f / 4095.0f * 3.0f;  // nominal; T011 calibrates under load
}

namespace {
constexpr int PIN_VBAT_ADC = 27;       // 100k/100k divider from the pack + (T026)
constexpr uint16_t NO_DIVIDER_MV = 2000;  // a floating GP27 reads ~1.4 V here
struct PctRow { uint8_t pct; uint16_t vbat_mv, vsys_mv; };
// tools/battery_pct_table.py on context/battery/run1-discharge-to-cutoff-2026-12-16.csv
// (planning repo): sink 25.04 h at ~200 mA, then idle 5.34 h at ~25 mA (2.6% of the
// charge); sink samples raised by the load drop (Vbat 125 -> 94 mV, VSYS 160 -> 132 mV).
constexpr PctRow PCT_TABLE[] = {
  {100, 4101, 4259}, {95, 4037, 4192}, {90, 4013, 4165}, {85, 3997, 4149}, {80, 3975, 4124},
  {75, 3957, 4105}, {70, 3930, 4077}, {65, 3885, 4030}, {60, 3846, 3989}, {55, 3815, 3954},
  {50, 3786, 3924}, {45, 3756, 3891}, {40, 3712, 3842}, {35, 3656, 3782}, {30, 3598, 3721},
  {25, 3550, 3670}, {20, 3501, 3617}, {15, 3439, 3552}, {10, 3371, 3482}, {5, 3245, 3347},
  {0, 2489, 2547},
};
constexpr size_t PCT_ROWS = sizeof PCT_TABLE / sizeof PCT_TABLE[0];

int lookup(uint16_t mv, bool vbat) {
  auto v = [&](size_t i) { return (int)(vbat ? PCT_TABLE[i].vbat_mv : PCT_TABLE[i].vsys_mv); };
  if (mv >= v(0)) return 100;
  if (mv <= v(PCT_ROWS - 1)) return 0;
  size_t i = 1;
  while (mv < v(i)) i++;  // v(i) <= mv < v(i - 1)
  int p0 = PCT_TABLE[i].pct, p1 = PCT_TABLE[i - 1].pct;
  return p0 + ((int)mv - v(i)) * (p1 - p0) / (v(i - 1) - v(i));
}
}  // namespace

uint16_t power_vbat_mv() {
  analogReadResolution(12);
  analogRead(PIN_VBAT_ADC);  // discard, as for VSYS
  delayMicroseconds(50);
  uint32_t sum = 0;
  for (int i = 0; i < 64; i++) sum += analogRead(PIN_VBAT_ADC);
  return (uint16_t)lroundf(sum / 64.0f * 3300.0f / 4095.0f * 2.0f);
}

int power_pct_from_mv(uint16_t vbat_mv, uint16_t vsys_mv, bool usb) {
  if (vbat_mv >= NO_DIVIDER_MV) return lookup(vbat_mv, true);
  if (usb) return -1;  // VSYS is the USB voltage, and there is no divider
  return lookup(vsys_mv, false);
}

static bool sink_load = false;
static uint16_t level_vsys = 0;  // D104: the VSYS of the cached level (sink sag added back)
static bool level_have = false;

void power_set_sink_load(bool on) {
  sink_load = on;
  level_have = false;  // the next read sees the new load
}

BatteryLevel power_battery_level(bool fresh) {
  static BatteryLevel cached{-1, false};
  static uint32_t at = 0;
  bool& have = level_have;
  if (have && !fresh && millis() - at < 5000) return cached;
  bool usb = power_usb_present();
  uint16_t vsys = (uint16_t)lroundf(power_vsys_volts() * 1000.0f);
  uint16_t vbat = power_vbat_mv();
  static bool full = false;  // hysteresis, so a reading hovering at 4.1 V does not flicker
  if (!usb || vbat < NO_DIVIDER_MV) full = false;
  else if (vbat >= FULL_ON_MV) full = true;
  else if (vbat < FULL_OFF_MV) full = false;
  const uint16_t vb = vbat + (sink_load && vbat >= NO_DIVIDER_MV ? SINK_SAG_VBAT_MV : 0);
  const uint16_t vs = vsys + (sink_load ? SINK_SAG_VSYS_MV : 0);
  cached = {(int8_t)power_pct_from_mv(vb, vs, usb), usb, full};
  level_vsys = vs;
  at = millis();
  have = true;
  return cached;
}

bool power_battery_empty() {
  if (power_usb_present()) return false;  // VSYS is the USB voltage
  for (int i = 0; i < 3; i++) {
    if (i) delay(20);
    if (power_vsys_volts() * 1000.0f >= power_empty_mv()) return false;
  }
  return true;
}

uint16_t power_empty_mv() { return cfg::EMPTY_TEST_BUILD ? 4220 : bat_empty_mv(settings().bat_empty_code); }
uint16_t power_warn_mv() { return bat_warn_mv(settings().bat_warn_code); }

bool power_battery_low() {
  static bool low = false;
  const BatteryLevel b = power_battery_level();  // at most one fresh read every 5 s
  if (b.usb || !level_vsys) { low = false; return false; }
  const uint16_t warn = power_warn_mv();
  if (low) low = level_vsys < warn + 50;  // D104: hysteresis
  else low = level_vsys < warn;
  return low;
}

void power_release() {
  if (cfg::STAY_ON_WITH_USB && power_usb_present()) return;
  Serial.flush();
  display_settle();
  display_lines_low();  // Q56: keeps the image when the rail falls
  digitalWrite(cfg::PIN_HOLD, LOW);
  uint32_t t0 = millis();
  while (millis() - t0 < cfg::LATCH_OFF_WAIT_MS) delay(10);
  // Still running: no latch fitted, USB plugged in after the check, or a wake source
  // (RTC alarm, held button) is holding GATE low. Hold the rail again and let the
  // caller wait for a wake in software.
  digitalWrite(cfg::PIN_HOLD, HIGH);
  display_lines_restore();
}
