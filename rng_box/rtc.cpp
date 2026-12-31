#include "rtc.h"
#include <Wire.h>
#include "config.h"

namespace {
constexpr uint8_t ADDR = 0x68;
constexpr uint8_t REG_TIME = 0x00, REG_A1 = 0x07, REG_A2 = 0x0B, REG_CTRL = 0x0E, REG_STAT = 0x0F;
constexpr uint8_t STAT_OSF = 0x80, STAT_EN32K = 0x08, STAT_A2F = 0x02, STAT_A1F = 0x01;

bool rd(uint8_t reg, uint8_t* buf, uint8_t n) {
  Wire1.beginTransmission(ADDR);
  Wire1.write(reg);
  if (Wire1.endTransmission(false) != 0) return false;
  if (Wire1.requestFrom(ADDR, n) != n) return false;
  for (uint8_t i = 0; i < n; i++) buf[i] = Wire1.read();
  return true;
}

bool wr(uint8_t reg, const uint8_t* buf, uint8_t n) {
  Wire1.beginTransmission(ADDR);
  Wire1.write(reg);
  for (uint8_t i = 0; i < n; i++) Wire1.write(buf[i]);
  return Wire1.endTransmission() == 0;
}

uint8_t bcd(uint8_t v) { return (v >> 4) * 10 + (v & 0x0F); }

// Days since 1970-01-01 for a proleptic Gregorian date (H. Hinnant's days_from_civil).
int64_t days_from_civil(int y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return (int64_t)era * 146097 + (int64_t)doe - 719468;
}
}  // namespace

// The DS3231 runs on from its coin cell when the latch cuts the power. Cut in the middle of a
// read, it can hold SDA low and answer nothing until it gets the clocks it is waiting for.
static void bus_clear() {
  const int sda = cfg::PIN_RTC_SDA, scl = cfg::PIN_RTC_SCL;
  auto low = [](int pin) { digitalWrite(pin, LOW); pinMode(pin, OUTPUT); digitalWrite(pin, LOW); delayMicroseconds(10); };
  auto release = [](int pin) { pinMode(pin, INPUT_PULLUP); delayMicroseconds(10); };
  release(sda);
  release(scl);
  for (int i = 0; i < 9 && digitalRead(sda) == LOW; i++) { low(scl); release(scl); }
  low(scl); low(sda); release(scl); release(sda);  // a stop
}

bool rtc_begin() {
  Wire1.setSDA(cfg::PIN_RTC_SDA);
  Wire1.setSCL(cfg::PIN_RTC_SCL);
  Wire1.setClock(100000);  // as proven in rtc_check
  uint8_t s;
  for (int i = 0; i < 3; i++) {  // without the RTC the standby clock would stop
    bus_clear();
    Wire1.begin();
    if (rd(REG_STAT, &s, 1)) return true;
    Wire1.end();
    delay(2);
  }
  Wire1.begin();
  return false;
}

bool rtc_read_unix(int64_t& t) {
  uint8_t r[7];
  if (!rd(REG_TIME, r, 7)) return false;
  int sec = bcd(r[0] & 0x7F), min = bcd(r[1] & 0x7F), hour;
  if (r[2] & 0x40) hour = bcd(r[2] & 0x1F) % 12 + ((r[2] & 0x20) ? 12 : 0);  // 12 h mode
  else hour = bcd(r[2] & 0x3F);
  int day = bcd(r[4] & 0x3F), month = bcd(r[5] & 0x1F);
  int year = 2000 + bcd(r[6]) + ((r[5] & 0x80) ? 100 : 0);  // century bit
  t = days_from_civil(year, month, day) * 86400 + hour * 3600 + min * 60 + sec;
  return true;
}

bool rtc_set_unix(int64_t t) {
  int64_t days = t / 86400, secs = t % 86400;
  // civil_from_days (H. Hinnant), as in timeutil.cpp
  int64_t z = days + 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const unsigned doe = (unsigned)(z - era * 146097);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  int d = (int)(doy - (153 * mp + 2) / 5 + 1), m = (int)(mp < 10 ? mp + 3 : mp - 9);
  int y = (int)(yoe + era * 400 + (m <= 2));
  if (y < 2000 || y > 2199) return false;
  auto tobcd = [](int v) { return (uint8_t)(((v / 10) << 4) | (v % 10)); };
  uint8_t r[7] = {tobcd((int)(secs % 60)), tobcd((int)(secs / 60 % 60)), tobcd((int)(secs / 3600)),
                  (uint8_t)((days % 7 + 11) % 7 + 1), tobcd(d), tobcd(m), tobcd(y % 100)};
  if (y >= 2100) r[5] |= 0x80;  // century bit
  if (!wr(REG_TIME, r, 7)) return false;
  uint8_t s;
  if (!rd(REG_STAT, &s, 1)) return false;
  s &= ~STAT_OSF;
  return wr(REG_STAT, &s, 1);
}

bool rtc_time_valid() {
  uint8_t s;
  return rd(REG_STAT, &s, 1) && !(s & STAT_OSF);
}

// D092 (0.9.92): A2F only counts with A2IE on. The Alarm 2 registers always match every
// minute (the minute alarm and the switch-off mark both keep A2M2..A2M4 set), so A2F sets
// every minute even with A2IE off. With A2IE off the alarm cannot have pulled SQW (no wake),
// yet a SHIM power-on a minute or more after switch-off read A2F and was taken for a minute
// tick: with the intro due that powered off without drawing (Alec, 2026-12-24).
bool rtc_alarm2_fired() {
  uint8_t s, ctrl;
  return rd(REG_STAT, &s, 1) && (s & STAT_A2F) && rd(REG_CTRL, &ctrl, 1) && (ctrl & 0x02);
}

void rtc_clear_alarm_flags() {
  uint8_t s;
  if (!rd(REG_STAT, &s, 1)) return;
  s &= ~(STAT_EN32K | STAT_A2F | STAT_A1F);
  wr(REG_STAT, &s, 1);
}

bool rtc_set_minute_alarm(bool enabled) {
  const uint8_t a2[3] = {0x80, 0x80, 0x80};  // A2M2..A2M4 set: every minute at :00
  // EOSC=0, BBSQW=1, INTCN=1, A2IE as requested, A1IE=0 (Alarm 1 registers are scratch).
  const uint8_t ctrl = enabled ? 0x46 : 0x44;
  return wr(REG_A2, a2, 3) && wr(REG_CTRL, &ctrl, 1);
}

constexpr uint32_t MARK_MASK = 0x1FFFFF;  // 21 bits of seconds: wraps every ~24 days

bool rtc_mark_switch_off() {
  int64_t t;
  if (!rtc_read_unix(t)) return false;
  uint32_t v = (uint32_t)t & MARK_MASK;
  if (v == 0) v = 1;  // 0 means no mark
  const uint8_t a2[3] = {(uint8_t)(0x80 | (v & 0x7F)), (uint8_t)(0x80 | ((v >> 7) & 0x7F)),
                         (uint8_t)(0x80 | ((v >> 14) & 0x7F))};
  return wr(REG_A2, a2, 3);
}

int32_t rtc_since_switch_off() {
  uint8_t a2[3];
  int64_t t;
  if (!rd(REG_A2, a2, 3) || !rtc_read_unix(t)) return -1;
  const uint32_t v = (a2[0] & 0x7Fu) | (uint32_t)(a2[1] & 0x7F) << 7 | (uint32_t)(a2[2] & 0x7F) << 14;
  if (v == 0) return -1;
  return (int32_t)(((uint32_t)t - v) & MARK_MASK);
}

bool rtc_scratch_read(uint32_t& v) {
  uint8_t b[4];
  if (!rd(REG_A1, b, 4)) return false;
  v = b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
  return true;
}

bool rtc_scratch_write(uint32_t v) {
  const uint8_t b[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)};
  return wr(REG_A1, b, 4);
}
