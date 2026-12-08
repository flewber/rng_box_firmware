// DS3231 on I2C1 (T003). The RTC keeps UTC (D007). The per-minute Alarm 2 pulls SQW low,
// which wakes the board through the latch; clear the flag before releasing HOLD.
#pragma once
#include <Arduino.h>

bool rtc_begin();                       // false if the DS3231 does not answer
bool rtc_read_unix(int64_t& unix_utc);  // seconds since 1970-01-01 UTC
bool rtc_time_valid();                  // false if OSF is set (oscillator stopped, time lost)
bool rtc_set_unix(int64_t unix_utc);    // sets the time (24 h mode, century bit) and clears OSF
bool rtc_alarm2_fired();                // A2F: this wake is a minute tick
void rtc_clear_alarm_flags();           // clears A1F and A2F (releases SQW)
// Alarm 2 every minute at :00 with BBSQW=1 and INTCN=1 (as proven in rtc_check), and
// A2IE on or off. Off for the static standby screen (no wakes, D006).
bool rtc_set_minute_alarm(bool enabled);

// 4 bytes of coin-cell backed memory: the Alarm 1 registers (0x07 to 0x0A). Alarm 1 is
// never enabled (A1IE = 0), so its registers are free. Used to remember what the panel
// shows across a power-off (ui.cpp), so the next update can be a partial refresh without
// any flash write. Unverified on the bench: all 32 bits should read back (datasheet
// register map), but confirm before relying on it.
bool rtc_scratch_read(uint32_t& v);
bool rtc_scratch_write(uint32_t v);
