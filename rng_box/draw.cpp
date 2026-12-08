#include "draw.h"
#include <math.h>
#include <string.h>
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

// Filled quadrilateral as two triangles.
static void quad(GFXcanvas1& c, float x0, float y0, float x1, float y1, float x2, float y2, float x3,
                 float y3, uint16_t col) {
  c.fillTriangle(lroundf(x0), lroundf(y0), lroundf(x1), lroundf(y1), lroundf(x2), lroundf(y2), col);
  c.fillTriangle(lroundf(x0), lroundf(y0), lroundf(x2), lroundf(y2), lroundf(x3), lroundf(y3), col);
}

// One gear silhouette: round body plus 8 tapered, square-cut teeth.
static void gear_shape(GFXcanvas1& c, int16_t cx, int16_t cy, float body, float tip, float hb, float ht, uint16_t col) {
  for (int i = 0; i < 8; i++) {
    float a = i * (float)M_PI / 4;  // teeth at 0, 45, 90 ... degrees (one straight up, as in the reference)
    float ux = cosf(a), uy = sinf(a), vx = -uy, vy = ux;
    float r0 = body - 2;  // start inside the body so there is no seam
    quad(c, cx + r0 * ux - hb * vx, cy + r0 * uy - hb * vy, cx + tip * ux - ht * vx, cy + tip * uy - ht * vy,
         cx + tip * ux + ht * vx, cy + tip * uy + ht * vy, cx + r0 * ux + hb * vx, cy + r0 * uy + hb * vy, col);
  }
  c.fillCircle(cx, cy, lroundf(body), col);
}

void gear(GFXcanvas1& c, bool selected) {
  // Outline style (Alec's reference, 2026-12-08): bold outlined gear, 8 slightly tapered square
  // teeth, and a large outlined circle in the middle. Drawn as black silhouette, then the same
  // shape inset by the stroke in white, then the centre ring.
  const int16_t cx = c.width() - 30, cy = c.height() - 30;
  const float tip = 21.0f, body = 16.5f, hb = 4.6f, ht = 3.4f, t = 3.0f;
  gear_shape(c, cx, cy, body, tip, hb, ht, BLACK);
  gear_shape(c, cx, cy, body - t, tip - t, hb - t * 0.8f, ht - t * 0.8f, WHITE);
  c.fillCircle(cx, cy, 9, BLACK);
  c.fillCircle(cx, cy, 6, WHITE);
  if (selected) {
    c.drawRect(cx - 26, cy - 26, 52, 52, BLACK);
    c.drawRect(cx - 25, cy - 25, 50, 50, BLACK);
  }
}

void button(GFXcanvas1& c, const char* label, int16_t x, int16_t y, int16_t w, int16_t h, bool selected) {
  int16_t bx, by;
  uint16_t bw, bh;
  c.drawRect(x, y, w, h, BLACK);
  if (selected) {
    c.drawRect(x + 1, y + 1, w - 2, h - 2, BLACK);
    c.drawRect(x + 2, y + 2, w - 4, h - 4, BLACK);
  }
  c.setFont(FONT_SMALL);
  c.setTextSize(1);
  c.setTextColor(BLACK);
  c.getTextBounds(label, 0, 0, &bx, &by, &bw, &bh);
  c.setCursor(x + (w - (int16_t)bw) / 2 - bx, y + (h - (int16_t)bh) / 2 - by);
  c.print(label);
}

void die(GFXcanvas1& c, int16_t x, int16_t y, int16_t size, uint8_t value) {
  const int16_t r = size / 8, t = size >= 80 ? 5 : 3;  // corner radius, border thickness
  c.fillRoundRect(x, y, size, size, r, BLACK);
  c.fillRoundRect(x + t, y + t, size - 2 * t, size - 2 * t, r - t > 2 ? r - t : 2, WHITE);
  // Pip grid at 1/4, 1/2, 3/4. Bit i of PIPS[v] = grid cell i (row-major 3 x 3).
  static const uint16_t PIPS[7] = {0, 0x010, 0x044, 0x054, 0x145, 0x155, 0x16D};
  const int16_t pr = size / 11;
  for (int i = 0; i < 9; i++) {
    if (!(PIPS[value <= 6 ? value : 0] >> i & 1)) continue;
    int16_t px = x + size * (1 + i % 3) / 4, py = y + size * (1 + i / 3) / 4;
    c.fillCircle(px, py, pr, BLACK);
  }
}

static void suit_shape(GFXcanvas1& c, float cx, float cy, float s, uint8_t suit, uint16_t col) {
  switch (suit) {
    case 0: {  // clubs: three lobes and a flared stem
      float r = s * 0.23f;
      c.fillCircle(lroundf(cx), lroundf(cy - s * 0.24f), lroundf(r), col);
      c.fillCircle(lroundf(cx - s * 0.25f), lroundf(cy + s * 0.06f), lroundf(r), col);
      c.fillCircle(lroundf(cx + s * 0.25f), lroundf(cy + s * 0.06f), lroundf(r), col);
      c.fillCircle(lroundf(cx), lroundf(cy), lroundf(r * 0.7f), col);
      c.fillTriangle(lroundf(cx), lroundf(cy), lroundf(cx - s * 0.2f), lroundf(cy + s * 0.5f),
                     lroundf(cx + s * 0.2f), lroundf(cy + s * 0.5f), col);
      break;
    }
    case 1:  // diamonds
      quad(c, cx, cy - s * 0.5f, cx + s * 0.36f, cy, cx, cy + s * 0.5f, cx - s * 0.36f, cy, col);
      break;
    case 2: {  // hearts: two lobes over a point
      float r = s * 0.27f;
      c.fillCircle(lroundf(cx - s * 0.24f), lroundf(cy - s * 0.18f), lroundf(r), col);
      c.fillCircle(lroundf(cx + s * 0.24f), lroundf(cy - s * 0.18f), lroundf(r), col);
      c.fillTriangle(lroundf(cx - s * 0.5f), lroundf(cy - s * 0.1f), lroundf(cx + s * 0.5f), lroundf(cy - s * 0.1f),
                     lroundf(cx), lroundf(cy + s * 0.5f), col);
      break;
    }
    default: {  // spades: an upside-down heart plus a flared stem
      float r = s * 0.25f;
      c.fillCircle(lroundf(cx - s * 0.22f), lroundf(cy + s * 0.08f), lroundf(r), col);
      c.fillCircle(lroundf(cx + s * 0.22f), lroundf(cy + s * 0.08f), lroundf(r), col);
      c.fillTriangle(lroundf(cx - s * 0.46f), lroundf(cy + s * 0.02f), lroundf(cx + s * 0.46f), lroundf(cy + s * 0.02f),
                     lroundf(cx), lroundf(cy - s * 0.5f), col);
      c.fillTriangle(lroundf(cx), lroundf(cy + s * 0.1f), lroundf(cx - s * 0.2f), lroundf(cy + s * 0.5f),
                     lroundf(cx + s * 0.2f), lroundf(cy + s * 0.5f), col);
      break;
    }
  }
}

void suit(GFXcanvas1& c, int16_t cx, int16_t cy, int16_t s, uint8_t st) {
  suit_shape(c, cx, cy, s, st, BLACK);
  if (st == 1 || st == 2) {  // red suits hollow: same shape, smaller, in white
    float k = s >= 40 ? 0.12f : 0.2f;
    float in = s * (1 - 2 * k);
    float dy = st == 2 ? s * 0.03f : 0;  // the heart's lobes sit high; keep the rim even
    suit_shape(c, cx, cy - dy, in, st, WHITE);
  }
}

void with_commas(char* out, size_t n, uint32_t v) {
  char tmp[16];
  snprintf(tmp, sizeof tmp, "%lu", (unsigned long)v);
  size_t len = strlen(tmp), j = 0;
  for (size_t i = 0; i < len && j + 1 < n; i++) {
    if (i && (len - i) % 3 == 0 && j + 2 < n) out[j++] = ',';
    out[j++] = tmp[i];
  }
  out[j] = 0;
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
