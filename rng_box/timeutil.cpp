#include "timeutil.h"
#include "settings.h"

const char* const WEEKDAY_SHORT[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
const char* const MONTH_SHORT[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                     "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

// H. Hinnant's public-domain algorithms (proleptic Gregorian).
int64_t days_from_civil(int y, int m, int d) {
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return (int64_t)era * 146097 + (int64_t)doe - 719468;
}

Civil civil_from_unix(int64_t t) {
  int64_t days = t >= 0 ? t / 86400 : (t - 86399) / 86400;
  int64_t secs = t - days * 86400;
  Civil c;
  c.hour = (int)(secs / 3600);
  c.minute = (int)(secs / 60 % 60);
  c.second = (int)(secs % 60);
  c.weekday = (int)((days % 7 + 11) % 7);  // 1970-01-01 was a Thursday
  int64_t z = days + 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const unsigned doe = (unsigned)(z - era * 146097);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  c.day = (int)(doy - (153 * mp + 2) / 5 + 1);
  c.month = (int)(mp < 10 ? mp + 3 : mp - 9);
  c.year = (int)(yoe + era * 400 + (c.month <= 2));
  return c;
}

int64_t unix_from_civil(int y, int m, int d, int hh, int mm, int ss) {
  return days_from_civil(y, m, d) * 86400 + hh * 3600 + mm * 60 + ss;
}

int days_in_month(int y, int m) {
  static const uint8_t D[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
  return m == 2 && leap ? 29 : D[(m - 1) % 12];
}

static int nth_sunday(int y, int m, int n) {  // day of month
  int wd = (int)((days_from_civil(y, m, 1) % 7 + 11) % 7);
  return 1 + (7 - wd) % 7 + 7 * (n - 1);
}

bool us_dst_active(int64_t utc, int utc_offset_min) {
  int64_t ls = utc + utc_offset_min * 60;  // local standard time
  int y = civil_from_unix(ls).year;
  int64_t start = unix_from_civil(y, 3, nth_sunday(y, 3, 2), 2, 0, 0);
  int64_t end = unix_from_civil(y, 11, nth_sunday(y, 11, 1), 1, 0, 0);  // 02:00 DST = 01:00 standard
  return ls >= start && ls < end;
}

bool local_dst_now(int64_t utc) {
  return settings().us_dst && us_dst_active(utc, settings().utc_offset_min);
}

int64_t local_from_utc(int64_t utc) {
  return utc + settings().utc_offset_min * 60 + (local_dst_now(utc) ? 3600 : 0);
}

int64_t utc_from_local(int64_t local) {
  int64_t utc = local - settings().utc_offset_min * 60;
  if (settings().us_dst && us_dst_active(utc - 3600, settings().utc_offset_min)) utc -= 3600;
  return utc;
}
