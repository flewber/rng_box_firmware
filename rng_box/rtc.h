// DS3231 on I2C1 (T003). The RTC keeps UTC (D007). The per-minute Alarm 2 pulls SQW low,
// which wakes the board through the latch; clear the flag before releasing HOLD.
#pragma once
#include <Arduino.h>

bool rtc_begin();                       // false if the DS3231 does not answer
bool rtc_read_unix(int64_t& unix_utc);  // seconds since 1970-01-01 UTC
bool rtc_time_valid();                  // false if OSF is set (oscillator stopped, time lost)
bool rtc_set_unix(int64_t unix_utc);    // sets the time (24 h mode, century bit) and clears OSF
bool rtc_alarm2_fired();                // A2F with A2IE on: this wake is a minute tick (D092)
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

// Switch-off marker (0.9.52, T037). Alarm 2 fires every minute because its three mask bits
// (bit 7 of 0x0B to 0x0D) are set; the other 21 bits are then ignored by the alarm and
// serve as storage. Right before HOLD drops, the firmware stores the time there. A boot
// with no visible wake source within LATCH_REBOOT_WINDOW_S of that time is the board
// rebooting during its own switch-off, so it must not take HOLD; any other such boot is a
// tap too quick to see, and wakes the box. Call after rtc_set_minute_alarm(), which
// clears the marker.
bool rtc_mark_switch_off();
// Seconds since the last switch-off mark, or -1 if there is none or the RTC is unreadable.
int32_t rtc_since_switch_off();
