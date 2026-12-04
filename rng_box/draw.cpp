#include "draw.h"
#include <math.h>
#include <Fonts/FreeSansBold12pt7b.h>
#include <Fonts/FreeSansBold18pt7b.h>
#include <Fonts/FreeSansBold24pt7b.h>

namespace draw {
const GFXfont* const FONT_SMALL = &FreeSansBold12pt7b;
const GFXfont* const FONT_MED = &FreeSansBold18pt7b;
const GFXfont* const FONT_BIG = &FreeSansBold24pt7b;

void clear(GFXcanvas1& c) { c.fillScreen(WHITE); }

void text_at(GFXcanvas1& c, const char* s, int16_t x, int16_t baseline, const GFXfont* f) {
  c.setFont(f);
  c.setTextSize(1);
  c.setTextColor(BLACK);
  c.setCursor(x, baseline);
  c.print(s);
}

void text_centered(GFXcanvas1& c, const char* s, int16_t baseline, const GFXfont* f, uint8_t size) {
  int16_t bx, by;
  uint16_t bw, bh;
  c.setFont(f);
  c.setTextSize(size);
  c.setTextColor(BLACK);
  c.getTextBounds(s, 0, baseline, &bx, &by, &bw, &bh);
  c.setCursor((c.width() - (int16_t)bw) / 2 - bx, baseline);
  c.print(s);
  c.setTextSize(1);
}

void title(GFXcanvas1& c, const char* s) {
  text_at(c, s, 12, 32, FONT_MED);
  c.drawFastHLine(0, 44, c.width(), BLACK);
}

void menu(GFXcanvas1& c, const char* const* items, uint8_t n, int sel, int16_t top) {
  const int16_t row = 34;
  for (uint8_t i = 0; i < n; i++) {
    int16_t y = top + i * row;
    text_at(c, items[i], 24, y + 24, FONT_SMALL);
    if (i == sel) {
      c.drawRect(14, y, c.width() - 28 - 60, row - 4, BLACK);
      c.drawRect(15, y + 1, c.width() - 30 - 60, row - 6, BLACK);
    }
  }
}

void gear(GFXcanvas1& c, bool selected) {
  const int16_t cx = c.width() - 30, cy = c.height() - 30;
  for (int i = 0; i < 8; i++) {  // teeth
    float a = i * (float)M_PI / 4;
    c.fillCircle(cx + (int16_t)lroundf(13 * cosf(a)), cy + (int16_t)lroundf(13 * sinf(a)), 4, BLACK);
  }
  c.fillCircle(cx, cy, 12, BLACK);
  c.fillCircle(cx, cy, 5, WHITE);
  if (selected) {
    c.drawRect(cx - 24, cy - 24, 48, 48, BLACK);
    c.drawRect(cx - 23, cy - 23, 46, 46, BLACK);
  }
}

void arrow_up(GFXcanvas1& c, int16_t cx, int16_t tip_y) {
  c.fillTriangle(cx, tip_y, cx - 24, tip_y + 30, cx + 24, tip_y + 30, BLACK);
  c.fillRect(cx - 8, tip_y + 30, 16, 40, BLACK);
}

void status(GFXcanvas1& c, bool battery_low) {
  if (!battery_low) return;
  // Battery outline, top-right (T011 may restyle).
  const int16_t x = c.width() - 44, y = 8;
  c.drawRect(x, y, 32, 16, BLACK);
  c.fillRect(x + 32, y + 5, 3, 6, BLACK);
  c.fillRect(x + 3, y + 3, 5, 10, BLACK);
}
}  // namespace draw
