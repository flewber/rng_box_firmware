// Time zones (D050). One entry per standard UTC offset, UTC-12 to UTC+14, so every offset
// can be chosen; Mountain and Arizona share UTC-7 (with and without US DST). A zone is
// identified by its (utc_offset_min, us_dst) pair in Settings, so the clock math in
// timeutil.cpp is unchanged and no index is stored.
// Daylight saving: the firmware knows only the US / Canada rule. Zones outside North
// America are therefore represented by places that keep the same offset all year, so the
// clock is right year round.
#pragma once
#include <Arduino.h>

struct TzZone {
  int16_t offset_min;    // standard time offset from UTC
  bool us_dst;           // follows US / Canada daylight saving
  const char* name;      // "standard" name in the menu
  const char* std_abbr;  // label on the clock face in standard time
  const char* dst_abbr;  // label in daylight time
};
constexpr TzZone TZ_ZONES[] = {
  {-720, false, "Baker Island", "AoE", "AoE"},
  {-660, false, "US Samoa", "SST", "SST"},
  {-600, false, "US Hawaii", "HST", "HST"},
  {-570, false, "Marquesas", "MART", "MART"},
  {-540, true, "US Alaska", "AKST", "AKDT"},
  {-480, true, "US Pacific", "PST", "PDT"},
  {-420, true, "US Mountain", "MST", "MDT"},
  {-420, false, "US Arizona", "MST", "MST"},
  {-360, true, "US Central", "CST", "CDT"},
  {-300, true, "US Eastern", "EST", "EDT"},
  {-240, false, "Puerto Rico", "AST", "AST"},
  {-210, true, "Newfoundland", "NST", "NDT"},
  {-180, false, "Brazil", "BRT", "BRT"},
  {-120, false, "South Georgia", "GST", "GST"},
  {-60, false, "Cape Verde", "CVT", "CVT"},
  {0, false, "UTC", "UTC", "UTC"},
  {60, false, "West Africa", "WAT", "WAT"},
  {120, false, "South Africa", "SAST", "SAST"},
  {180, false, "Moscow", "MSK", "MSK"},
  {210, false, "Iran", "IRST", "IRST"},
  {240, false, "Gulf", "GST", "GST"},
  {270, false, "Afghanistan", "AFT", "AFT"},
  {300, false, "Pakistan", "PKT", "PKT"},
  {330, false, "India", "IST", "IST"},
  {345, false, "Nepal", "NPT", "NPT"},
  {360, false, "Bangladesh", "BST", "BST"},
  {390, false, "Myanmar", "MMT", "MMT"},
  {420, false, "Indochina", "ICT", "ICT"},
  {480, false, "Singapore", "SGT", "SGT"},
  {525, false, "Eucla", "ACWST", "ACWST"},
  {540, false, "Japan", "JST", "JST"},
  {570, false, "Darwin", "ACST", "ACST"},
  {600, false, "Brisbane", "AEST", "AEST"},
  {630, false, "Lord Howe", "LHST", "LHST"},
  {660, false, "Solomon Islands", "SBT", "SBT"},
  {720, false, "Fiji", "FJT", "FJT"},
  {765, false, "Chatham", "CHAST", "CHAST"},
  {780, false, "Tonga", "TOT", "TOT"},
  {840, false, "Line Islands", "LINT", "LINT"},
};
constexpr uint8_t TZ_ZONE_COUNT = sizeof TZ_ZONES / sizeof TZ_ZONES[0];

// The zone matching the settings, or -1 (an offset / DST pair from an older firmware that
// is not in the list: menus and the face then show the bare offset).
inline int tz_find(int16_t offset_min, uint8_t us_dst) {
  for (uint8_t i = 0; i < TZ_ZONE_COUNT; i++)
    if (TZ_ZONES[i].offset_min == offset_min && TZ_ZONES[i].us_dst == (bool)us_dst) return i;
  return -1;
}

enum TzLabel : uint8_t { TZ_LABEL_UTC = 0, TZ_LABEL_STANDARD = 1, TZ_LABEL_BOTH = 2, TZ_LABEL_COUNT };
constexpr const char* TZ_LABEL_NAMES[TZ_LABEL_COUNT] = {"UTC", "standard", "both"};
