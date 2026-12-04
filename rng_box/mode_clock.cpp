// Clock: STUB for T010. Shows UTC HH:MM and Unix seconds. T010 adds the time zone, US DST,
// 12/24 h, the Y2038 countdown, the gear on dial turn, Set time, and the real standby face.
#include <time.h>
#include "draw.h"
#include "modes.h"
#include "rtc.h"

namespace {
void face(GFXcanvas1& c, int64_t unix_minute, bool time_ok, bool standby) {
  char buf[32];
  if (!time_ok) {
    draw::text_centered(c, "Time not set", 150, draw::FONT_MED);
    return;
  }
  time_t t = (time_t)(unix_minute * 60);
  struct tm tm;
  gmtime_r(&t, &tm);
  snprintf(buf, sizeof buf, "%02d:%02d", tm.tm_hour, tm.tm_min);
  draw::text_centered(c, buf, 160, draw::FONT_BIG, 2);
  snprintf(buf, sizeof buf, "%04d-%02d-%02d UTC", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
  draw::text_centered(c, buf, 210, draw::FONT_SMALL);
  if (standby) draw::text_centered(c, "standby", 280, draw::FONT_SMALL);
}

class ClockMode : public Mode {
 public:
  const char* title() const override { return "Clock"; }
  void enter() override { last_minute_ = -1; }
  void generate() override {}  // T010: what Generate does on the clock page
  bool tick(uint32_t now_ms) override {
    if (now_ms - last_poll_ < 1000 && last_minute_ >= 0) return false;
    last_poll_ = now_ms;
    int64_t t;
    bool ok = rtc_read_unix(t) && rtc_time_valid();
    int64_t m = ok ? t / 60 : -2;
    if (m == last_minute_) return false;
    hour_changed_ = last_minute_ >= 0 && m >= 0 && m / 60 != last_minute_ / 60;
    last_minute_ = m;
    return true;
  }
  void render(GFXcanvas1& c) override {
    draw::title(c, title());
    face(c, last_minute_, last_minute_ >= 0, false);
  }
  // D015: one full refresh per hour, partial otherwise.
  Refresh refresh_hint() override { return hour_changed_ ? Refresh::Full : Refresh::Auto; }

 private:
  int64_t last_minute_ = -1;
  uint32_t last_poll_ = 0;
  bool hour_changed_ = false;
};

ClockMode instance;
}  // namespace

Mode& clock_mode() { return instance; }

void clock_render_standby(GFXcanvas1& c, int64_t unix_minute, bool battery_low) {
  draw::clear(c);
  face(c, unix_minute, true, true);
  draw::status(c, battery_low);
}
