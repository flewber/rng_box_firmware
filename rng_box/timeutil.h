// Calendar arithmetic for the clock (T010). Everything is in seconds since 1970-01-01;
// the RTC keeps UTC (D007), local time = UTC + offset + 1 h during US daylight saving.
#pragma once
#include <stdint.h>

struct Civil { int year, month, day, hour, minute, second, weekday; };  // weekday 0 = Sunday

int64_t days_from_civil(int y, int m, int d);
Civil civil_from_unix(int64_t t);
int64_t unix_from_civil(int y, int m, int d, int hh, int mm, int ss);
int days_in_month(int y, int m);
// US rule since 2007: from the second Sunday in March, 02:00 local standard time, to the
// first Sunday in November, 02:00 local daylight time.
bool us_dst_active(int64_t utc, int utc_offset_min);
// Local time for display, using the clock settings.
int64_t local_from_utc(int64_t utc);
bool local_dst_now(int64_t utc);
// Inverse, for Set time (entered in local time).
int64_t utc_from_local(int64_t local);

extern const char* const WEEKDAY_SHORT[7];
extern const char* const MONTH_SHORT[12];
