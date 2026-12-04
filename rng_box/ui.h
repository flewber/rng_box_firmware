// Screen state machine (context/ui-spec.md section 3, D006), auto-standby, standby
// screens, and the power-off / wake cycle.
#pragma once
#include <Arduino.h>
#include "input.h"

// After a wake. panel_tag is what the DS3231 scratch said the panel showed at the last
// power-off (0 = unknown). rtc_ok: the RTC answered.
void ui_boot(WakeSource wake, uint32_t panel_tag, bool rtc_ok);
void ui_loop();
