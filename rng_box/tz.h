// Named time zones and the zone label on the clock face (D046). A named zone sets
// utc_offset_min and us_dst for the rest of the time code (timeutil.cpp), so the clock math
// is unchanged; Other keeps the hand-set offset and US daylight saving switch.
#pragma once
#include <Arduino.h>

struct TzZone {
  const char* name;      // menu text
  int16_t offset_min;    // standard time offset from UTC
  bool us_dst;           // follows US daylight saving
  const char* std_abbr;  // label in standard time
  const char* dst_abbr;  // label in daylight time
};
constexpr TzZone TZ_ZONES[] = {
  {"Other", 0, false, nullptr, nullptr},  // index 0: hand-set offset (older settings)
  {"US Eastern", -300, true, "EST", "EDT"},
  {"US Central", -360, true, "CST", "CDT"},
  {"US Mountain", -420, true, "MST", "MDT"},
  {"US Arizona", -420, false, "MST", "MST"},
  {"US Pacific", -480, true, "PST", "PDT"},
  {"US Alaska", -540, true, "AKST", "AKDT"},
  {"US Hawaii", -600, false, "HST", "HST"},
  {"UTC", 0, false, "UTC", "UTC"},
};
constexpr uint8_t TZ_ZONE_COUNT = sizeof TZ_ZONES / sizeof TZ_ZONES[0];
constexpr uint8_t TZ_CENTRAL = 2;  // D027 default

enum TzLabel : uint8_t { TZ_LABEL_UTC = 0, TZ_LABEL_STANDARD = 1, TZ_LABEL_BOTH = 2, TZ_LABEL_COUNT };
constexpr const char* TZ_LABEL_NAMES[TZ_LABEL_COUNT] = {"UTC", "standard", "both"};
