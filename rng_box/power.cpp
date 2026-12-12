#include "power.h"
#include "config.h"

static uint32_t hold_us = 0;

void power_hold() {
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

bool power_battery_low() {
  return false;  // T011: voltage-to-% table for the 5200 mAh pack (D011), true below 15%
}

void power_release() {
  if (cfg::STAY_ON_WITH_USB && power_usb_present()) return;
  Serial.flush();
  digitalWrite(cfg::PIN_HOLD, LOW);
  uint32_t t0 = millis();
  while (millis() - t0 < cfg::LATCH_OFF_WAIT_MS) delay(10);
  // Still running: no latch fitted, USB plugged in after the check, or a wake source
  // (RTC alarm, held button) is holding GATE low. Hold the rail again and let the
  // caller wait for a wake in software.
  digitalWrite(cfg::PIN_HOLD, HIGH);
}
