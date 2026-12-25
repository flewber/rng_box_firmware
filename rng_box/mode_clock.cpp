// Clock (T010, D007, D015). Full-screen face, updated once a minute. Display modes:
// time, Y2038, time big + Y2038 small, Y2038 big + time small. Turning the dial shows the
// gear (hides 8 s after the last input, as in Life, D016); clicking it opens the clock
// settings: display, time zone (submenu, D046), zone label, 12/24 h, Set time.
// D081 (Alec, 2026-12-24): the Action button runs the default action on every clock page
// (face, settings, Set time, Digit layout); the display mode is only a Clock setting. A click
// on the face shows the gear (as a turn does) instead of stepping the display mode.
// The RTC keeps UTC (D007). Y2038: signed 32-bit Unix time ends at 0x7FFFFFFF
// (2038-01-19 03:14:07 UTC) and then wraps to 1901-12-13 20:45:52 UTC.
#include <stdio.h>
#include "draw.h"
#include "modes.h"
#include "power.h"
#include "rtc.h"
#include "timeutil.h"
#include "tz.h"

namespace {
constexpr int64_t Y2038 = 0x7FFFFFFFLL;
constexpr uint32_t GEAR_HIDE_MS = 8000;
const char* const DISPLAY_NAMES[4] = {"time", "Y2038", "time + Y2038", "Y2038 + time"};

void fmt_offset(char* out, size_t n, int off_min) {
  int a = off_min < 0 ? -off_min : off_min;
  if (a % 60) snprintf(out, n, "UTC%c%d:%02d", off_min < 0 ? '-' : '+', a / 60, a % 60);
  else if (a) snprintf(out, n, "UTC%c%d", off_min < 0 ? '-' : '+', a / 60);
  else snprintf(out, n, "UTC");
}

// "3:47" + "PM" (12 h) or "15:47" (24 h)
void fmt_time(char* out, size_t n, const char** ampm, const Civil& l) {
  if (settings().clock_24h) {
    snprintf(out, n, "%02d:%02d", l.hour, l.minute);
    *ampm = "";
  } else {
    int h = l.hour % 12;
    snprintf(out, n, "%d:%02d", h ? h : 12, l.minute);
    *ampm = l.hour < 12 ? "AM" : "PM";
  }
}

// Big time in condensed seven-segment digits (Alec, 2026-12-08: 50% taller than the first
// version; normal-width digits would not fit 400 px). AM/PM goes on the date line.
constexpr float BIG_WF = 0.40f;  // the Y2038 hex digits still use seg_text with this
// Digit layout for the 180 px time face (Clock settings > Digit layout, 0.9.12). Defaults
// tuned by Alec on the box, 2026-12-14 (0.9.14): height 180, width 70, digit to digit 25,
// colon to digit 20, digit to edge 30. "18:88" is then 391 px wide, so the empty left part
// of the leading 1's cell is off screen; its lit segments are not.
// 0.9.17: Alec's second tuning, with room for AM / PM: 12 h = 170, 65, 23, 18, 51. The 24 h
// clock (always 4 digits, no AM / PM) has its own layout: the same digits, centred
// ("23:59" is 362 px, 19 px each side); Alec confirmed it as the 24 h default (0.9.20).
constexpr draw::SegLayout LAYOUT_DEFAULT = {170, 65, 23, 18, 51};
constexpr draw::SegLayout LAYOUT24_DEFAULT = {170, 65, 23, 18, 19};
draw::SegLayout clock_layout() {
  const Settings& s = settings();
  if (s.clock_24h) {
    if (!s.clock24_set) return LAYOUT24_DEFAULT;
    return {s.clock24_h, s.clock24_w, s.clock24_gap, s.clock24_cgap, s.clock24_edge};
  }
  if (!s.clock_layout_set) return LAYOUT_DEFAULT;
  return {s.clock_h, s.clock_w, s.clock_gap, s.clock_cgap, s.clock_edge};
}
// AM / PM just below and to the right of the last digit (Alec, 0.9.15); its size and place
// are part of the Digit layout (0.9.16). x, y: from the last digit's bottom-right corner to
// the letters' top-left.
struct AmpmLayout { int16_t h, w, mw, x, y, sp; };  // mw: the M's own width (0.9.18)
constexpr AmpmLayout AMPM_DEFAULT = {17, 14, 16, 10, -15, 3};  // Alec's tuning, 0.9.20
AmpmLayout ampm_layout() {
  const Settings& s = settings();
  if (!s.ampm_set) return AMPM_DEFAULT;
  return {s.ampm_h, s.ampm_w, s.ampm_mw ? s.ampm_mw : s.ampm_w, s.ampm_x, s.ampm_y, s.ampm_sp};
}
void ampm_mark(GFXcanvas1& c, const char* ampm, int16_t y, const draw::SegLayout& L, const AmpmLayout& A) {
  if (!*ampm) return;
  const int16_t right = c.width() - L.edge, bottom = y + L.h;
  draw::text_boxed(c, ampm, right + A.x, bottom + A.y, A.w, A.h, A.sp, A.mw);
}

// h: 180 on the time face; other heights scale every value in proportion.
void big_time(GFXcanvas1& c, const Civil& l, int16_t y, int16_t h) {
  char t[8];
  const char* ampm;
  fmt_time(t, sizeof t, &ampm, l);
  draw::SegLayout L = clock_layout();
  AmpmLayout A = ampm_layout();
  if (h != 180) {
    const float k = h / 180.0f;
    L = {(int16_t)(L.h * k), (int16_t)(L.w * k), (int16_t)(L.gap * k), (int16_t)(L.cgap * k), (int16_t)(L.edge * k)};
    A = {(int16_t)(A.h * k), (int16_t)(A.w * k), (int16_t)(A.mw * k), (int16_t)(A.x * k), (int16_t)(A.y * k),
         (int16_t)(A.sp * k)};
  }
  draw::seg_time(c, t, y, L);
  ampm_mark(c, ampm, y, L, A);
}

// Zone label on the face (D046): UTC offset, the zone's abbreviation (CST / CDT), or both.
// Other (a hand-set offset) has no name, so it always shows the offset.
void zone_label(char* out, size_t n, int64_t utc) {
  const Settings& s = settings();
  const bool dst = local_dst_now(utc);
  char off[16];
  fmt_offset(off, sizeof off, s.utc_offset_min + (dst ? 60 : 0));
  const int zi = tz_find(s.utc_offset_min, s.us_dst);
  const char* abbr = zi < 0 ? nullptr : dst ? TZ_ZONES[zi].dst_abbr : TZ_ZONES[zi].std_abbr;
  if (!abbr || s.tz_label == TZ_LABEL_UTC || (s.tz_label == TZ_LABEL_BOTH && !strcmp(abbr, off)))
    snprintf(out, n, "%s", off);
  else if (s.tz_label == TZ_LABEL_STANDARD) snprintf(out, n, "%s", abbr);
  else snprintf(out, n, "%s %s", abbr, off);
}

void date_line(char* out, size_t n, const Civil& l, int64_t utc, bool with_ampm) {
  char tz[24], t[8];
  const char* ampm;
  zone_label(tz, sizeof tz, utc);
  fmt_time(t, sizeof t, &ampm, l);
  snprintf(out, n, "%s%s%s %d %s %d  %s", with_ampm ? ampm : "", with_ampm && *ampm ? "  " : "",
           WEEKDAY_SHORT[l.weekday], l.day, MONTH_SHORT[l.month - 1], l.year, tz);
}

// D107: the short countdown on one line with the hex (time + Y2038): "4,043d to go", with
// hours under 10 days ("5d 3h"), minutes under a day ("3h 12m"), seconds in the last hour
// ("12m 5s"; the clock page then redraws every second and never sleeps).
void countdown(char* out, size_t n, int64_t utc) {
  const int64_t r = Y2038 - utc;
  const int32_t d = (int32_t)(r / 86400), h = (int32_t)(r / 3600 % 24), m = (int32_t)(r / 60 % 60), sec = (int32_t)(r % 60);
  char v[16];
  if (d >= 10) { draw::with_commas(v, sizeof v, (uint32_t)d); snprintf(out, n, "%sd to go", v); }
  else if (d >= 1) snprintf(out, n, "%dd %dh to go", (int)d, (int)h);
  else if (r >= 3600) snprintf(out, n, "%dh %dm to go", (int)h, (int)m);
  else snprintf(out, n, "%dm %ds to go", (int)m, (int)sec);
}

// "4,147 d 3 h 12 m to go" or, after the wrap, what 32-bit time reads. D107: in the last hour
// "12 m 5 s to go" (seconds).
void y2038_line(char* out, size_t n, int64_t utc) {
  if (utc <= Y2038 && Y2038 - utc < 3600) {
    const int64_t r = Y2038 - utc;
    snprintf(out, n, "%d m %d s to go", (int)(r / 60), (int)(r % 60));
  } else if (utc <= Y2038) {
    int64_t r = (Y2038 - utc) / 60;  // whole minutes left
    char d[16];
    draw::with_commas(d, sizeof d, (uint32_t)(r / 1440));
    snprintf(out, n, "%s d %d h %d m to go", d, (int)(r / 60 % 24), (int)(r % 60));
  } else {
    Civil w = civil_from_unix((int32_t)(uint32_t)utc);
    snprintf(out, n, "32-bit time says %d-%02d-%02d", w.year, w.month, w.day);
  }
}

void hex_big(GFXcanvas1& c, int64_t utc, int16_t y, int16_t h) {
  char hex[12];
  snprintf(hex, sizeof hex, "%08lX", (unsigned long)(uint32_t)utc);
  // D107: the "0x" gets its measured width plus a gap (a fixed 34 px let the digits run into it).
  int16_t bx, by;
  uint16_t bw, bh;
  c.setFont(draw::FONT_MED);
  c.getTextBounds("0x", 0, 0, &bx, &by, &bw, &bh);
  const int16_t px = bx + (int16_t)bw + 10;
  int16_t w = draw::seg_width(hex, h);
  int16_t x = (c.width() - w - px) / 2;
  draw::text_at(c, "0x", x, y + h, draw::FONT_MED);
  draw::seg_text(c, hex, x + px, y, h);
}

// The face for one minute. Pure function of the minute and the settings, so the standby
// face can be re-rendered after a cold boot (T002 partial refresh).
// unix_s (D107): the exact second, for the last hour of the countdown; -1 = the minute.
void face(GFXcanvas1& c, int64_t unix_minute, bool time_ok, int64_t unix_s = -1) {
  char buf[48];
  if (!time_ok) {
    draw::text_centered(c, "Time not set", 130, draw::FONT_MED);
    draw::text_centered(c, "turn the dial, click the gear,", 180, draw::FONT_SMALL);
    draw::text_centered(c, "then Set time", 208, draw::FONT_SMALL);
    return;
  }
  const int64_t utc = unix_s >= 0 ? unix_s : unix_minute * 60;
  const Civil l = civil_from_unix(local_from_utc(utc));
  // Show battery (0.9.23): the icon sits at y 11..32 top right (0.9.29), so the big digits start
  // lower; in time + Y2038 they are also shorter (150 -> 140 px) to keep the lines below.
  const bool bat = settings().clock_battery;
  switch (settings().clock_display % 4) {
    case 0:  // time
      big_time(c, l, bat ? 38 : 32, 180);
      date_line(buf, sizeof buf, l, utc, false);  // AM / PM sits under the time
      draw::text_centered(c, buf, 262, draw::FONT_SMALL);
      break;
    case 1: {  // Y2038
      draw::text_centered(c, "Y2038", 34, draw::FONT_MED);
      hex_big(c, utc, 60, 70);
      y2038_line(buf, sizeof buf, utc);
      draw::text_centered(c, buf, 184, draw::FONT_SMALL);
      char dec[20];
      draw::with_commas(dec, sizeof dec, (uint32_t)utc);
      snprintf(buf, sizeof buf, "%s of 2,147,483,647 s", dec);
      draw::text_centered(c, buf, 214, draw::FONT_SMALL);
      break;
    }
    case 2: {  // time big, Y2038 small
      // D115: the digits exactly as the "time" face (same size and place); the date line a
      // little higher than there (252, "time" has 262) and the Y2038 line under it.
      big_time(c, l, bat ? 38 : 32, 180);
      date_line(buf, sizeof buf, l, utc, false);  // AM / PM sits under the time
      draw::text_centered(c, buf, 252, draw::FONT_SMALL);
      // D107: one line, the date line's size: "0x6953B2C0  4,043d to go".
      if (utc <= Y2038) {
        char cd[24];
        countdown(cd, sizeof cd, utc);
        snprintf(buf, sizeof buf, "0x%08lX  %s", (unsigned long)(uint32_t)utc, cd);
      } else {
        y2038_line(buf, sizeof buf, utc);
      }
      draw::text_centered(c, buf, 284, draw::FONT_SMALL);
      break;
    }
    default: {  // Y2038 big, time small
      hex_big(c, utc, bat ? 40 : 36, 70);
      y2038_line(buf, sizeof buf, utc);
      draw::text_centered(c, buf, 150, draw::FONT_SMALL);
      char t[8];
      const char* ampm;
      fmt_time(t, sizeof t, &ampm, l);
      snprintf(buf, sizeof buf, "%s%s%s", t, *ampm ? " " : "", ampm);
      draw::text_centered(c, buf, 200, draw::FONT_MED);
      date_line(buf, sizeof buf, l, utc, false);
      draw::text_centered(c, buf, 232, draw::FONT_SMALL);
      break;
    }
  }
}

void zone_text(char* out, size_t n, int zi, uint8_t label);

// Set time, in local time (D063, Alec 2026-12-24: option A of T041). A normal menu page:
// Year, Month, Day (with the weekday), Hour (12 or 24 h as Clock settings say), Minute,
// Save; the footer names the time zone. Click a row: a pop-up list of its values (D048),
// dot on the current one; turn moves, click takes it, Back closes. Back on the rows
// cancels; Save sets the clock (seconds 0).
class TimeEditor {
 public:
  void begin(int64_t local) {
    Civil l = civil_from_unix(local);
    v_[0] = l.year < 2025 ? 2026 : l.year; v_[1] = l.month; v_[2] = l.day; v_[3] = l.hour; v_[4] = l.minute;
    sel_ = 0;
    pop_ = false;
  }
  // 0 editing, 1 saved, -1 cancelled
  int on_event(Event e) {
    if (pop_) {
      // D082: the lists loop both ways, as the 1 in N digit wheel
      if (e == Event::TurnCW) pop_sel_ = (pop_sel_ + 1) % count(sel_);
      else if (e == Event::TurnCCW) pop_sel_ = (pop_sel_ + count(sel_) - 1) % count(sel_);
      else if (e == Event::Click) { v_[sel_] = LO[sel_] + pop_sel_; pop_ = false; clamp_day(); }
      else if (e == Event::Back) pop_ = false;
      return 0;
    }
    if (e == Event::TurnCW && sel_ < ROWS - 1) sel_++;
    else if (e == Event::TurnCCW && sel_ > 0) sel_--;
    else if (e == Event::Click) {
      if (sel_ == ROWS - 1) return 1;
      pop_ = true;
      pop_sel_ = v_[sel_] - LO[sel_];
    } else if (e == Event::Back) return -1;
    return 0;
  }
  int64_t local() const { return unix_from_civil(v_[0], v_[1], v_[2], v_[3], v_[4], 0); }
  void render(GFXcanvas1& c) const {
    const bool h24 = settings().clock_24h;
    static char rows[ROWS][32];
    char hv[8];
    snprintf(rows[0], 32, "Year: %d", v_[0]);
    snprintf(rows[1], 32, "Month: %02d (%s)", v_[1], MONTH_LONG[v_[1] - 1]);  // D082
    snprintf(rows[2], 32, "Day: %d (%s)", v_[2], WEEKDAY_LONG[weekday(v_[2])]);
    hour_text(hv, sizeof hv, v_[3], h24);
    snprintf(rows[3], 32, "Hour: %s", hv);
    snprintf(rows[4], 32, "Minute: %02d", v_[4]);
    snprintf(rows[5], 32, "Save");
    const char* items[ROWS] = {rows[0], rows[1], rows[2], rows[3], rows[4], rows[5]};
    const Settings& s = settings();
    char zt[40], foot[64];
    zone_text(zt, sizeof zt, tz_find(s.utc_offset_min, s.us_dst), s.tz_label);
    snprintf(foot, sizeof foot, "%s, seconds set to 0", zt);
    draw::menu_page(c, "Set time", items, ROWS, sel_, foot);
    if (!pop_) return;
    // One name buffer per field, so each pop-up keeps its own scroll window (draw.cpp).
    static char years[75][6], months[12][18], days[31][18], hours[24][8], mins[60][4];
    const char* list[75];
    const int n = count(sel_);
    for (int i = 0; i < n; i++) {
      const int v = LO[sel_] + i;
      switch (sel_) {
        case 0: snprintf(years[i], 6, "%d", v); list[i] = years[i]; break;
        case 1: snprintf(months[i], 18, "%02d (%s)", v, MONTH_LONG[i]); list[i] = months[i]; break;
        case 2: snprintf(days[i], 18, "%d (%s)", v, WEEKDAY_SHORT[weekday(v)]); list[i] = days[i]; break;
        case 3: hour_text(hours[i], 8, v, h24); list[i] = hours[i]; break;
        default: snprintf(mins[i], 4, "%02d", v); list[i] = mins[i]; break;
      }
    }
    draw::popup(c, list, n, pop_sel_, v_[sel_] - LO[sel_]);
  }

 private:
  static constexpr int ROWS = 6;
  static constexpr int LO[5] = {2025, 1, 1, 0, 0};
  static constexpr const char* MONTH_LONG[12] = {"January", "February", "March", "April", "May", "June", "July",
                                                 "August", "September", "October", "November", "December"};
  static constexpr const char* WEEKDAY_LONG[7] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday",
                                                  "Friday", "Saturday"};
  int count(int f) const {
    static const int N[5] = {75, 12, 31, 24, 60};
    return f == 2 ? days_in_month(v_[0], v_[1]) : N[f];
  }
  int weekday(int day) const { return civil_from_unix(unix_from_civil(v_[0], v_[1], day, 12, 0, 0)).weekday; }
  static void hour_text(char* out, size_t n, int h, bool h24) {
    if (h24) snprintf(out, n, "%02d", h);
    else snprintf(out, n, "%d %s", h % 12 ? h % 12 : 12, h < 12 ? "AM" : "PM");
  }
  void clamp_day() {
    const int dim = days_in_month(v_[0], v_[1]);
    if (v_[2] > dim) v_[2] = dim;
  }
  int v_[5] = {2026, 1, 1, 0, 0};
  int sel_ = 0, pop_sel_ = 0;
  bool pop_ = false;
};

// Digit layout is last: it is shown only in developer mode (D031), so the list is cut short.
enum ClockItem : uint8_t { CI_DISPLAY, CI_ZONE, CI_LABEL, CI_24H, CI_BATTERY, CI_SET, CI_LAYOUT, CI_COUNT };
// Clock settings > Time zone (D046): the named zones, then Other's offset and DST switch.
// A zone's text in the Time zone pop-up and row (D050), following the Zone label setting:
// UTC "UTC-6, US DST", standard "US Central", both "US Central (UTC-6)". The list is the
// same 39 zones whatever the label.
void zone_text(char* out, size_t n, int zi, uint8_t label) {
  const Settings& s = settings();
  char off[12];
  if (zi < 0) {  // not in the list (older settings): the bare offset
    fmt_offset(off, sizeof off, s.utc_offset_min);
    snprintf(out, n, "%s%s", off, s.us_dst ? ", US DST" : "");
    return;
  }
  const TzZone& z = TZ_ZONES[zi];
  fmt_offset(off, sizeof off, z.offset_min);
  if (label == TZ_LABEL_UTC) snprintf(out, n, "%s%s", off, z.us_dst ? ", US DST" : "");
  else if (label == TZ_LABEL_STANDARD || z.offset_min == 0) snprintf(out, n, "%s", z.name);
  else snprintf(out, n, "%s (%s)", z.name, off);
}
uint8_t clock_items() { return settings().developer ? CI_COUNT : CI_LAYOUT; }

// Clock settings > Digit layout: a live preview of the time face. Turn changes the
// selected value by 1 px, click moves to the next one, Back saves and leaves.
enum LayoutField : uint8_t { LF_H, LF_W, LF_GAP, LF_CGAP, LF_EDGE, LF_AH, LF_AW, LF_AMW, LF_AX, LF_AY, LF_ASP,
                             LF_SAMPLE, LF_RESET, LF_COUNT };
const char* const LF_NAMES[LF_COUNT] = {"Height", "Width", "Digit to digit", "Colon to digit", "Digit to edge",
                                        "AM/PM height", "AM/PM width", "AM/PM M width", "AM/PM x", "AM/PM y",
                                        "AM/PM spacing",
                                        "Sample", "Reset to defaults"};
const char* const SAMPLES[3] = {"18:88", "8:88", "now"};

class ClockMode : public Mode {
 public:
  enum class Pop : uint8_t { None, Display, Zone, Label };  // D048 pop-up lists
  const char* title() const override { return "Clock"; }
  void enter() override {
    last_minute_ = -1;
    page_ = Page::Face;
    gear_shown_ = false;
    read_time();
  }
  void leave() override { settings_save(); }  // a setting may have changed
  void generate() override {}                  // D081: nothing; Action is the default action
  bool action_is_default() const override { return true; }
  bool on_event(Event e) override {
    last_input_ = millis();
    switch (page_) {
      case Page::Face:
        if (e == Event::TurnCW || e == Event::TurnCCW || (e == Event::Click && !gear_shown_)) {
          gear_shown_ = true;  // D081: a click shows the gear too
          return true;
        }
        if (e == Event::Click && gear_shown_) { page_ = Page::Settings; sel_ = 0; pop_ = Pop::None; return true; }
        return false;  // Back: Home
      case Page::Settings: return settings_event(e);
      case Page::Layout: return layout_event(e);
      case Page::SetTime: {
        int r = editor_.on_event(e);
        if (r == 1) {
          rtc_set_unix(utc_from_local(editor_.local()));
          read_time();
        }
        if (r != 0) page_ = Page::Settings;
        return true;
      }
    }
    return false;
  }
  bool tick(uint32_t now_ms) override {
    bool redraw = false;
    if (page_ == Page::Face && gear_shown_ && now_ms - last_input_ >= GEAR_HIDE_MS) {
      gear_shown_ = false;
      redraw = true;
    }
    // D107: in the countdown's last hour the face shows seconds: poll 5 times a second and
    // redraw when the second changes.
    const bool fast = final_hour();
    if (now_ms - last_poll_ >= (fast ? 200u : 1000u) || last_minute_ == -1) {
      last_poll_ = now_ms;
      int64_t prev = last_minute_, prev_s = last_s_;
      read_time();
      if (last_minute_ != prev) {
        hour_changed_ = prev >= 0 && last_minute_ >= 0 && last_minute_ / 60 != prev / 60;
        redraw |= page_ == Page::Face;
      }
      if (fast && last_s_ != prev_s && settings().clock_display % 4) redraw |= page_ == Page::Face;
    }
    return redraw;
  }
  void render(GFXcanvas1& c) override {
    switch (page_) {
      case Page::Face:
        face(c, last_minute_, last_minute_ >= 0, final_hour() ? last_s_ : -1);
        if (settings().clock_battery) {  // D032 icon, top right (Clock settings > Show battery)
          BatteryLevel b = power_battery_level();
          draw::battery_icon(c, b.pct, b.usb, b.full, power_battery_low());
        }
        if (gear_shown_) draw::gear(c, true);
        break;
      case Page::Settings: render_settings(c); break;
      case Page::SetTime: editor_.render(c); break;
      case Page::Layout: render_layout(c); break;
    }
  }
  // D015: one full refresh per hour on the face, partial otherwise.
  Refresh refresh_hint() override {
    Refresh r = hour_changed_ && page_ == Page::Face ? Refresh::Full : Refresh::Auto;
    hour_changed_ = false;
    return r;
  }

 private:
  enum class Page : uint8_t { Face, Settings, SetTime, Layout };
 public:
  bool takes_hold() const override { return page_ == Page::Layout && lf_ == LF_RESET; }
 private:

  bool layout_event(Event e) {
    Settings& s = settings();
    const bool turn = e == Event::TurnCW || e == Event::TurnCCW;
    const int d = e == Event::TurnCW ? 1 : -1;
    if (turn && lf_ >= LF_AH && lf_ <= LF_ASP) {
      if (!s.ampm_set) {  // first change: start from the defaults
        s.ampm_set = 1;
        s.ampm_h = AMPM_DEFAULT.h; s.ampm_w = AMPM_DEFAULT.w; s.ampm_mw = AMPM_DEFAULT.mw;
        s.ampm_x = AMPM_DEFAULT.x; s.ampm_y = AMPM_DEFAULT.y; s.ampm_sp = AMPM_DEFAULT.sp;
      }
      if (!s.ampm_mw) s.ampm_mw = s.ampm_w;  // settings from 0.9.17: M was as wide as A / P
      static const int LO[6] = {4, 2, 2, -120, -100, 0}, HI[6] = {80, 60, 60, 60, 80, 40};
      const int i = lf_ - LF_AH;
      int cur = i == 0 ? s.ampm_h : i == 1 ? s.ampm_w : i == 2 ? s.ampm_mw : i == 3 ? s.ampm_x : i == 4 ? s.ampm_y : s.ampm_sp;
      int nv = cur + d;
      if (nv >= LO[i] && nv <= HI[i]) {
        if (i == 0) s.ampm_h = nv; else if (i == 1) s.ampm_w = nv; else if (i == 2) s.ampm_mw = nv;
        else if (i == 3) s.ampm_x = nv; else if (i == 4) s.ampm_y = nv; else s.ampm_sp = nv;
      }
    } else if (turn && lf_ <= LF_EDGE) {
      const bool h24 = s.clock_24h;  // each clock mode has its own digit layout (0.9.17)
      uint8_t& set = h24 ? s.clock24_set : s.clock_layout_set;
      uint8_t* v[5] = {h24 ? &s.clock24_h : &s.clock_h, h24 ? &s.clock24_w : &s.clock_w,
                       h24 ? &s.clock24_gap : &s.clock_gap, h24 ? &s.clock24_cgap : &s.clock_cgap,
                       h24 ? &s.clock24_edge : &s.clock_edge};
      if (!set) {  // first change: start from the defaults
        const draw::SegLayout D = h24 ? LAYOUT24_DEFAULT : LAYOUT_DEFAULT;
        set = 1;
        *v[0] = D.h; *v[1] = D.w; *v[2] = D.gap; *v[3] = D.cgap; *v[4] = D.edge;
      }
      static const uint8_t LO[5] = {40, 20, 0, 0, 0}, HI[5] = {250, 150, 80, 80, 200};
      int nv = *v[lf_] + d;
      if (nv >= LO[lf_] && nv <= HI[lf_]) *v[lf_] = nv;
    } else if (turn && lf_ == LF_SAMPLE) {
      sample_ = (sample_ + (d > 0 ? 1 : 2)) % 3;
    } else if (e == Event::Click) {
      lf_ = (lf_ + 1) % LF_COUNT;  // Reset: click only loops back to Height
      // 24 h: no AM / PM, and the time is always 4 digits, so no sample choice (Alec): skip
      // those lines.
      if (s.clock_24h && lf_ == LF_AH) lf_ = LF_RESET;
    } else if (e == Event::Hold && lf_ == LF_RESET) {
      if (s.clock_24h) s.clock24_set = 0;  // hold: this clock mode's layout back to the defaults
      else { s.clock_layout_set = 0; s.ampm_set = 0; }
    } else if (e == Event::Back) {
      settings_save();
      page_ = Page::Settings;
    }
    return true;  // Action does nothing here
  }

  void render_layout(GFXcanvas1& c) {
    const draw::SegLayout L = clock_layout();
    char t[8];
    if (settings().clock_24h) snprintf(t, sizeof t, "88:88");  // 24 h is always 4 digits (06:00)
    else if (sample_ < 2) snprintf(t, sizeof t, "%s", SAMPLES[sample_]);
    else if (last_minute_ >= 0) {
      const char* ampm;
      fmt_time(t, sizeof t, &ampm, civil_from_unix(local_from_utc(last_minute_ * 60)));
    } else snprintf(t, sizeof t, "12:00");
    draw::seg_time(c, t, 32, L);
    if (!settings().clock_24h) ampm_mark(c, "PM", 32, L, ampm_layout());  // as on the face
    char line[48];
    const AmpmLayout A = ampm_layout();
    const int16_t vals[11] = {L.h, L.w, L.gap, L.cgap, L.edge, A.h, A.w, A.mw, A.x, A.y, A.sp};
    if (lf_ <= LF_ASP) snprintf(line, sizeof line, "%s: %d px", LF_NAMES[lf_], vals[lf_]);
    else if (lf_ == LF_SAMPLE) snprintf(line, sizeof line, "Sample: %s", SAMPLES[sample_]);
    else snprintf(line, sizeof line, "Reset to defaults: hold");
    draw::text_at(c, line, 8, 22, draw::FONT_SMALL);
    if (settings().clock_24h)  // 6 lines in 24 h: the digit values and Reset
      snprintf(line, sizeof line, "%d/6", lf_ <= LF_EDGE ? lf_ + 1 : 6);
    else
      snprintf(line, sizeof line, "%d/%d", lf_ + 1, LF_COUNT);
    {
      int16_t bx, by;
      uint16_t bw, bh;
      c.setFont(draw::FONT_SMALL);
      c.getTextBounds(line, 0, 0, &bx, &by, &bw, &bh);
      draw::text_at(c, line, c.width() - 4 - (int16_t)bw - bx, 22, draw::FONT_SMALL);  // right-aligned
    }
    if (lf_ >= LF_AH && lf_ <= LF_ASP)
      snprintf(line, sizeof line, "AM/PM %d %d %d %d %d %d%s", A.h, A.w, A.mw, A.x, A.y, A.sp,
               settings().ampm_set ? "" : " (defaults)");
    else
      snprintf(line, sizeof line, "%s %d %d %d %d %d%s", settings().clock_24h ? "24 h" : "12 h", L.h, L.w, L.gap,
               L.cgap, L.edge, (settings().clock_24h ? settings().clock24_set : settings().clock_layout_set) ? "" : " (defaults)");
    draw::text_centered(c, line, 262, draw::FONT_SMALL);
    draw::text_centered(c, "turn: change   click: next", 292, draw::FONT_SMALL);
  }
  uint8_t lf_ = 0, sample_ = 0;

  void read_time() {
    int64_t t;
    const bool ok = rtc_read_unix(t) && rtc_time_valid();
    last_minute_ = ok ? t / 60 : -2;
    last_s_ = ok ? t : -1;
  }
  bool final_hour() const { return last_s_ >= 0 && clock_y2038_final_hour(last_s_); }
 public:
  // D107: never standby in the countdown's last hour.
  uint32_t idle_timeout_ms() const override { return final_hour() ? UINT32_MAX : Mode::idle_timeout_ms(); }
 private:
  int64_t last_s_ = -1;
  uint8_t pop_count() const {
    return pop_ == Pop::Display ? 4 : pop_ == Pop::Zone ? TZ_ZONE_COUNT : TZ_LABEL_COUNT;
  }
  int pop_current() const {  // row of the saved value (dot)
    const Settings& s = settings();
    if (pop_ == Pop::Display) return s.clock_display % 4;
    if (pop_ == Pop::Label) return s.tz_label % TZ_LABEL_COUNT;
    return tz_find(s.utc_offset_min, s.us_dst);  // -1: not in the list, no dot
  }
  void open_pop(Pop p) {
    pop_ = p;
    int cur = pop_current();
    pop_sel_ = cur < 0 ? (p == Pop::Zone ? 8 : 0) : (uint8_t)cur;  // 8: US Central
  }
  // Pop-up open: turn moves, click chooses and closes, Back closes.
  bool pop_event(Event e) {
    Settings& s = settings();
    if (e == Event::TurnCW && pop_sel_ + 1 < pop_count()) pop_sel_++;
    else if (e == Event::TurnCCW && pop_sel_ > 0) pop_sel_--;
    else if (e == Event::Click) {
      if (pop_ == Pop::Display) s.clock_display = pop_sel_;
      else if (pop_ == Pop::Label) s.tz_label = pop_sel_;
      else {
        s.utc_offset_min = TZ_ZONES[pop_sel_].offset_min;
        s.us_dst = TZ_ZONES[pop_sel_].us_dst;
      }
      pop_ = Pop::None;
    } else if (e == Event::Back) pop_ = Pop::None;
    return true;
  }
  void render_pop(GFXcanvas1& c) {
    static char names[TZ_ZONE_COUNT][28];
    const char* items[TZ_ZONE_COUNT];
    const uint8_t n = pop_count();
    int64_t now = 0;
    rtc_read_unix(now);
    for (uint8_t i = 0; i < n; i++) {
      if (pop_ == Pop::Display) snprintf(names[i], 28, "%s", DISPLAY_NAMES[i]);
      else if (pop_ == Pop::Label) {
        Settings& s = settings();  // preview each label with the current zone
        const uint8_t keep = s.tz_label;
        s.tz_label = i;
        char z[24];
        zone_label(z, sizeof z, now);
        s.tz_label = keep;
        snprintf(names[i], 28, "%s (%s)", TZ_LABEL_NAMES[i], z);
      } else zone_text(names[i], 28, i, settings().tz_label);
      items[i] = names[i];
    }
    draw::popup(c, items, n, pop_sel_, pop_current());
  }

  bool settings_event(Event e) {
    Settings& s = settings();
    bool turn = e == Event::TurnCW || e == Event::TurnCCW;
    int d = e == Event::TurnCW ? 1 : -1;
    if (pop_ != Pop::None) return pop_event(e);
    if (turn) {
      int v = sel_ + d;
      if (v >= 0 && v < clock_items()) sel_ = v;
    } else if (e == Event::Click) {
      switch (sel_) {
        case CI_DISPLAY: open_pop(Pop::Display); break;
        case CI_ZONE: open_pop(Pop::Zone); break;
        case CI_LABEL: open_pop(Pop::Label); break;
        case CI_24H: s.clock_24h = !s.clock_24h; break;
        case CI_BATTERY: s.clock_battery = !s.clock_battery; break;
        case CI_LAYOUT: page_ = Page::Layout; lf_ = 0; break;
        case CI_SET: {
          int64_t t;
          if (!rtc_read_unix(t) || !rtc_time_valid()) t = unix_from_civil(2026, 12, 25, 8, 0, 0);
          editor_.begin(local_from_utc(t));
          page_ = Page::SetTime;
          break;
        }
      }
    } else if (e == Event::Back) {
      settings_save();
      page_ = Page::Face;
      gear_shown_ = false;
      last_minute_ = -1;  // redraw the face with the new settings
      read_time();
    }
    return true;  // Action does nothing here
  }
  void render_settings(GFXcanvas1& c) {
    const Settings& s = settings();
    static char lines[CI_COUNT][40];
    snprintf(lines[CI_DISPLAY], 40, "Display: %s", DISPLAY_NAMES[s.clock_display % 4]);
    char zt[32];
    zone_text(zt, sizeof zt, tz_find(s.utc_offset_min, s.us_dst), s.tz_label);
    snprintf(lines[CI_ZONE], 40, "Time zone: %s", zt);
    snprintf(lines[CI_LABEL], 40, "Zone label: %s", TZ_LABEL_NAMES[s.tz_label % TZ_LABEL_COUNT]);
    snprintf(lines[CI_24H], 40, "Clock: %s", s.clock_24h ? "24 h" : "12 h");
    snprintf(lines[CI_BATTERY], 40, "Show battery: %s", s.clock_battery ? "true" : "false");
    snprintf(lines[CI_SET], 40, "Set time");
    snprintf(lines[CI_LAYOUT], 40, "%cDigit layout", draw::DEV);  // developer only (T042 wrench)
    const char* items[CI_COUNT];
    for (uint8_t i = 0; i < CI_COUNT; i++) items[i] = lines[i];
    draw::menu_page(c, "Clock settings", items, clock_items(), sel_);
    if (pop_ != Pop::None) render_pop(c);
  }

  int64_t last_minute_ = -1;
  uint32_t last_poll_ = 0, last_input_ = 0;
  bool hour_changed_ = false, gear_shown_ = false;
  Pop pop_ = Pop::None;
  uint8_t pop_sel_ = 0;
  Page page_ = Page::Face;
  uint8_t sel_ = 0;
  TimeEditor editor_;
};

ClockMode instance;
}  // namespace

Mode& clock_mode() { return instance; }

// Bench aid (serial "Y" = "18:88", "y" = "8:88"): the time face with every segment lit,
// in the same layout as display mode 0, for checking digit and colon spacing.
void clock_render_test(GFXcanvas1& c, const char* t) {
  draw::clear(c);
  draw::seg_time(c, t, 32, clock_layout());
  ampm_mark(c, "PM", 32, clock_layout(), ampm_layout());
  draw::text_centered(c, "Mon 14 Dec 2026  UTC-6", 262, draw::FONT_SMALL);
  Serial.printf("[clock] test %s with the saved digit layout\n", t);
}

bool clock_y2038_final_hour(int64_t utc) { return utc <= Y2038 && Y2038 - utc < 3600; }

void clock_render_standby(GFXcanvas1& c, int64_t unix_minute, bool battery_low, int8_t fill, bool usb) {
  draw::clear(c);
  face(c, unix_minute, true);
  if (settings().clock_battery) draw::battery_icon_fill(c, fill, usb, battery_low);
  else draw::status(c, battery_low);
}
