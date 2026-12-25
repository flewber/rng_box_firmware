#include "draw.h"
#include "display.h"
#include <math.h>
#include <string.h>
#include <stdio.h>
#include <Fonts/FreeSansBold12pt7b.h>
#include <Fonts/FreeSansBold18pt7b.h>
#include <Fonts/FreeSansBold24pt7b.h>
#include <Fonts/FreeSansBold9pt7b.h>
#include "emblem.h"
#include "panel_icons.h"

namespace draw {
const GFXfont* const FONT_SMALL = &FreeSansBold12pt7b;
const GFXfont* const FONT_MED = &FreeSansBold18pt7b;
const GFXfont* const FONT_BIG = &FreeSansBold24pt7b;
const GFXfont* const FONT_TINY = &FreeSansBold9pt7b;

void clear(GFXcanvas1& c) { c.fillScreen(WHITE); }

void grey(GFXcanvas1& c, int16_t x, int16_t y, int16_t w, int16_t h) {
  for (int16_t dy = 0; dy < h; dy++)
    for (int16_t dx = (x + y + dy) & 1; dx < w; dx += 2) c.drawPixel(x + dx, y + dy, BLACK);
  if (&c == &display_canvas()) display_grey_mask().fillRect(x, y, w, h, BLACK);
}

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

void title(GFXcanvas1& c, const char* s, int16_t right) {
  int16_t bx, by;
  uint16_t bw, bh;
  c.setFont(FONT_MED);
  c.setTextSize(1);
  c.getTextBounds(s, 0, 0, &bx, &by, &bw, &bh);
  text_at(c, s, 12, 32, 12 + bx + bw <= c.width() - 4 - right ? FONT_MED : FONT_SMALL);  // long titles: smaller
  c.drawFastHLine(0, 44, c.width(), BLACK);
}

void emblem(GFXcanvas1& c, int16_t x, int16_t y, uint8_t scale) {
  if (scale <= 1) { c.drawBitmap(x, y, EMBLEM, EMBLEM_W, EMBLEM_H, BLACK); return; }
  // Shrunk: a pixel is black if any source pixel in its scale x scale block is.
  const int rb = (EMBLEM_W + 7) / 8;
  for (int py = 0; py < EMBLEM_H / scale; py++)
    for (int px = 0; px < EMBLEM_W / scale; px++) {
      bool on = false;
      for (int dy = 0; dy < scale && !on; dy++)
        for (int dx = 0; dx < scale && !on; dx++) {
          int sx = px * scale + dx, sy = py * scale + dy;
          on = pgm_read_byte(&EMBLEM[sy * rb + sx / 8]) & (0x80 >> (sx & 7));
        }
      if (on) c.drawPixel(x + px, y + py, BLACK);
    }
}

const char* const LOCKED = "LOCKED";

void lock_icon(GFXcanvas1& c, int16_t x, int16_t baseline) {
  const int16_t top = baseline - 18;
  c.fillRoundRect(x + 2, top, 10, 12, 5, BLACK);  // shackle: a ring 2 px thick
  c.fillRoundRect(x + 4, top + 2, 6, 10, 3, WHITE);
  c.fillRect(x, top + 8, 14, 10, BLACK);           // body
  c.fillRect(x + 6, top + 11, 2, 4, WHITE);        // keyhole
}

// "<lock> LOCKED <lock>" with the text's left edge at x.
static void locked_text(GFXcanvas1& c, int16_t x, int16_t baseline) {
  int16_t bx, by;
  uint16_t bw, bh;
  c.setFont(FONT_SMALL);
  c.setTextSize(1);
  c.getTextBounds(LOCKED, 0, 0, &bx, &by, &bw, &bh);
  lock_icon(c, x, baseline);
  text_at(c, LOCKED, x + 22, baseline, FONT_SMALL);
  lock_icon(c, x + 22 + bx + (int16_t)bw + 8, baseline);
}

void locked_centered(GFXcanvas1& c, int16_t baseline) {
  int16_t bx, by;
  uint16_t bw, bh;
  c.setFont(FONT_SMALL);
  c.setTextSize(1);
  c.getTextBounds(LOCKED, 0, 0, &bx, &by, &bw, &bh);
  const int16_t total = 22 + bx + (int16_t)bw + 8 + 14;
  locked_text(c, (c.width() - total) / 2, baseline);
}

void input_icon(GFXcanvas1& c, int16_t cx, int16_t cy, char kind) {
  if (kind == 'A') {  // the Action button as on the code cards (D072, Alec's Onshape drawing,
                      // 2026-12-24): a solid disc with a thin ring just inside its edge
    c.fillCircle(cx, cy, 13, BLACK);
    c.drawCircle(cx, cy, 10, WHITE);   // D097: outer ring 3 px (r 11 to 13), was 2 px
    c.fillCircle(cx, cy, 9, BLACK);
    return;
  }
  // The dial arrows printed on the box (assets/panel-icons), centred on (cx, cy).
  const bool cw = kind == 'R';
  const int16_t w = cw ? ICON_CW_W : ICON_CCW_W, h = cw ? ICON_CW_H : ICON_CCW_H;
  c.drawBitmap(cx - w / 2, cy - h / 2, cw ? ICON_CW : ICON_CCW, w, h, BLACK);
}

// Width of s in font f, in px.
static int16_t text_w(GFXcanvas1& c, const char* s, const GFXfont* f) {
  int16_t bx, by;
  uint16_t bw, bh;
  c.setFont(f);
  c.setTextSize(1);
  c.getTextBounds(s, 0, 0, &bx, &by, &bw, &bh);
  return bx + (int16_t)bw;
}

// A menu or pop-up row's text, never wider than max_w (D051): the normal font if it fits,
// else the 9 pt font, else cut to fit with "..". Nothing is drawn past the row's box.
static void item_text(GFXcanvas1& c, const char* s, int16_t x, int16_t baseline, int16_t max_w) {
  if (s == LOCKED) { locked_text(c, x, baseline); return; }
  if (text_w(c, s, FONT_SMALL) <= max_w) { text_at(c, s, x, baseline, FONT_SMALL); return; }
  if (text_w(c, s, FONT_TINY) <= max_w) { text_at(c, s, x, baseline - 1, FONT_TINY); return; }
  char buf[64];
  size_t n = strlen(s);
  if (n > sizeof buf - 3) n = sizeof buf - 3;
  while (n > 0) {
    memcpy(buf, s, n);
    strcpy(buf + n, "..");
    if (text_w(c, buf, FONT_TINY) <= max_w) break;
    n--;
  }
  text_at(c, buf, x, baseline - 1, FONT_TINY);
}

// Menus longer than the screen (D046): the window moves only when the cursor would leave it
// (down past the bottom item, or up past the top one). Hidden items above put an up arrow
// in the top row; hidden items below put a down arrow in the bottom row. The window is
// remembered per menu, keyed by the address of its first item's text (each menu builds its
// rows in its own static buffer or string table, so the key is stable while it is shown).
namespace {
struct MenuWin { const char* key; uint8_t first; };
MenuWin wins[8];
uint8_t win_next = 0;

uint8_t& menu_first(const char* key) {
  for (auto& w : wins) if (w.key == key) return w.first;
  MenuWin& w = wins[win_next++ % 8];
  w = {key, 0};
  return w.first;
}

// Items shown from `first` with `fit` rows: rows used by arrows do not hold items. An arrow
// only stands for two or more hidden items (Alec, 0.9.58): if a single item would hide behind
// it, that row shows the item instead. So `first` is never 1, and a down arrow always hides
// at least two.
uint8_t menu_cap(uint8_t n, uint8_t fit, uint8_t first) {
  uint8_t rows = fit - (first > 0 ? 1 : 0);
  if (n - first <= rows) return n - first;  // the rest fits: no down arrow
  return rows - 1;                          // a down arrow takes the bottom row
}

void arrow(GFXcanvas1& c, int16_t cx, int16_t cy, bool up) {
  const int16_t w = 12, h = 8;
  if (up) c.fillTriangle(cx - w, cy + h / 2, cx + w, cy + h / 2, cx, cy - h / 2, BLACK);
  else c.fillTriangle(cx - w, cy - h / 2, cx + w, cy - h / 2, cx, cy + h / 2, BLACK);
}
}  // namespace

void menu(GFXcanvas1& c, const char* const* items, uint8_t n, int sel, int16_t top, int16_t box_w,
          int16_t bottom) {
  if (box_w < 0) box_w = c.width() - 28;
  if (bottom < 0) bottom = c.height();
  const int16_t row = 34;
  const uint8_t fit = (uint8_t)((bottom - top) / row);
  uint8_t first = 0;
  if (n > fit && n > 0) {
    uint8_t& f = menu_first(items[0]);
    if (f >= n) f = 0;
    if (sel < 0) sel = 0;
    if (sel >= n) sel = n - 1;
    if (f == 1) f = 0;
    while (sel < f) { f--; if (f == 1) f = 0; }  // up past the top item
    while (sel >= f + menu_cap(n, fit, f) && f + 1 < n) { f++; if (f == 1) f = 2; }  // down past the bottom

    first = f;
  }
  const bool up = first > 0;
  const uint8_t cap = n > fit ? menu_cap(n, fit, first) : n;
  const bool down = first + cap < n;
  const int16_t ax = 14 + box_w / 2;
  uint8_t slot = 0;
  if (up) arrow(c, ax, top + (row - 4) / 2, true), slot++;
  for (uint8_t i = first; i < n && i < first + cap; i++, slot++) {
    int16_t y = top + slot * row;
    if (items[i] != LOCKED && items[i][0] == DEV) {  // developer-only row: wrench at the right
      item_text(c, items[i] + 1, 24, y + 24, box_w - 20 - 24);
      wrench_icon(c, 14 + box_w - 8 - 18, y + (row - 4 - 18) / 2);
    } else {
      item_text(c, items[i], 24, y + 24, box_w - 20);  // 10 px in from the box each side
    }
    if (i == sel) {
      c.drawRect(14, y, box_w, row - 4, BLACK);
      c.drawRect(15, y + 1, box_w - 2, row - 6, BLACK);
    }
  }
  if (down) arrow(c, ax, top + slot * row + (row - 4) / 2, false);
}

// Wrench (T042): open jaw top-right, handle down to the bottom-left. Drawn by hand, 18 x 18.
const uint8_t WRENCH[] PROGMEM = {
    0x00, 0x00, 0x00, 0x00, 0x78, 0x00, 0x00, 0xF0, 0x00, 0x00, 0xE0, 0x00, 0x00, 0xE1, 0x80,
    0x00, 0xE3, 0x80, 0x00, 0xF7, 0x80, 0x01, 0xFF, 0x00, 0x03, 0xFC, 0x00, 0x07, 0xE0, 0x00,
    0x0F, 0x80, 0x00, 0x1F, 0x00, 0x00, 0x3E, 0x00, 0x00, 0x7C, 0x00, 0x00, 0x78, 0x00, 0x00,
    0x30, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
void wrench_icon(GFXcanvas1& c, int16_t x, int16_t y) { c.drawBitmap(x, y, WRENCH, 18, 18, BLACK); }

void sim_strip(GFXcanvas1& c, const char* name, const char* meta, int16_t right) {
  const int16_t W = c.width() - right, H = c.height(), y = H - SIM_STRIP_H;
  c.fillRect(0, y, W, SIM_STRIP_H, WHITE);
  c.drawFastHLine(0, y - 1, W, BLACK);
  if (right) c.drawFastVLine(W, y - 1, SIM_STRIP_H + 1, BLACK);
  int16_t mw = 0;
  if (meta && *meta) {
    mw = text_w(c, meta, FONT_TINY);
    text_at(c, meta, W - 8 - mw, H - 9, FONT_TINY);
  }
  item_text(c, name, 6, H - 8, W - 6 - (mw ? mw + 18 : 8));  // shrinks to 9 pt if it must
}

void menu_page(GFXcanvas1& c, const char* title_text, const char* const* items, uint8_t n, int sel,
               const char* footer) {
  title(c, title_text, TITLE_ICON_W);  // room for the battery icon top right
  int16_t bottom = c.height();
  if (footer && *footer) {
    c.drawFastHLine(0, MENU_FOOTER_Y, c.width(), BLACK);
    text_centered(c, footer, c.height() - 10, FONT_SMALL);
    bottom = MENU_FOOTER_Y - 2;
  }
  menu(c, items, n, sel, MENU_TOP, -1, bottom);
}

// Pop-up list over a menu (D048), scrolling the same way as menu() (D049): the window
// moves only at its edges, and up / down arrows stand for two or more hidden rows.
// A dot marks the saved value (mark).
void popup(GFXcanvas1& c, const char* const* items, uint8_t n, uint8_t sel, int mark) {
  const int16_t row = 34;
  const uint8_t fit = n < 7 ? n : 7;
  const int16_t w = 296, h = fit * row + 16, x = c.width() - w - 8, y = 40;
  c.fillRect(x, y, w, h, WHITE);
  for (int k = 0; k < 3; k++) c.drawRect(x + k, y + k, w - 2 * k, h - 2 * k, BLACK);
  uint8_t first = 0;
  if (n > fit) {
    uint8_t& f = menu_first(items[0]);
    if (f >= n || f == 1) f = 0;
    if (sel >= n) sel = n - 1;
    while (sel < f) { f--; if (f == 1) f = 0; }
    while (sel >= f + menu_cap(n, fit, f) && f + 1 < n) { f++; if (f == 1) f = 2; }
    first = f;
  }
  const uint8_t cap = n > fit ? menu_cap(n, fit, first) : n;
  const int16_t box_w = w - 16, ax = x + 8 + box_w / 2;
  uint8_t slot = 0;
  if (first > 0) arrow(c, ax, y + 8 + (row - 4) / 2, true), slot++;
  for (uint8_t i = first; i < first + cap; i++, slot++) {
    int16_t ry = y + 8 + slot * row;
    if ((int)i == mark) c.fillCircle(x + 18, ry + 16, 5, BLACK);
    if (items[i] != LOCKED && items[i][0] == DEV) {  // developer-only row (D055)
      item_text(c, items[i] + 1, x + 32, ry + 24, box_w - 34 - 24);
      wrench_icon(c, x + 32 + box_w - 34 - 18, ry + (row - 4 - 18) / 2);
    } else {
      item_text(c, items[i], x + 32, ry + 24, box_w - 34);  // dot column left, 10 px right margin
    }
    if (i == sel) {
      c.drawRect(x + 8, ry, box_w, row - 4, BLACK);
      c.drawRect(x + 9, ry + 1, box_w - 2, row - 6, BLACK);
    }
  }
  if (first + cap < n) arrow(c, ax, y + 8 + slot * row + (row - 4) / 2, false);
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
  // 0.9.49 (Alec): an opaque square out to the screen's right and bottom edges, so nothing
  // under the gear (a running simulation) shows through it
  c.fillRect(cx - 29, cy - 29, c.width() - (cx - 29), c.height() - (cy - 29), WHITE);
  gear_shape(c, cx, cy, body, tip, hb, ht, BLACK);
  gear_shape(c, cx, cy, body - t, tip - t, hb - t * 0.8f, ht - t * 0.8f, WHITE);
  c.fillCircle(cx, cy, 9, BLACK);
  c.fillCircle(cx, cy, 6, WHITE);
  if (selected) {
    c.drawRect(cx - 26, cy - 26, 52, 52, BLACK);
    c.drawRect(cx - 25, cy - 25, 50, 50, BLACK);
  }
}

void info_icon(GFXcanvas1& c, bool selected, bool above_gear) {
  const int16_t cx = c.width() - 30, cy = c.height() - (above_gear ? 88 : 30);
  // above the gear: no gap to its square; out to the right edge (0.9.49), and to the bottom edge
  // when it sits alone in the corner
  c.fillRect(cx - 29, cy - 29, c.width() - (cx - 29), above_gear ? 60 : c.height() - (cy - 29), WHITE);
  c.fillCircle(cx, cy, 20, BLACK);  // ring, 3 px like the gear's stroke
  c.fillCircle(cx, cy, 17, WHITE);
  c.fillCircle(cx, cy - 9, 3, BLACK);  // the dot of the i
  c.fillRect(cx - 2, cy - 3, 5, 14, BLACK);
  if (selected) {
    c.drawRect(cx - 26, cy - 26, 52, 52, BLACK);
    c.drawRect(cx - 25, cy - 25, 50, 50, BLACK);
  }
}

uint8_t text_page(GFXcanvas1& c, const char* title_s, const char* text, uint8_t page, bool big) {
  // Baselines: first line at TOP, LINE apart. One page uses down to LAST_ONE; with several,
  // they stop at LAST_MANY to leave room for the page footer.
  const int16_t X = 12, TOP = big ? 74 : 66, LINE = big ? 27 : 20, LAST_ONE = 290, LAST_MANY = 268;
  constexpr int MAX_LINES = 64, MAX_PAGES = 8;
  const int16_t maxw = c.width() - 2 * X;
  title(c, title_s);
  const GFXfont* font = big ? FONT_SMALL : FONT_TINY;
  c.setFont(font);
  c.setTextSize(1);
  c.setTextWrap(false);
  // 1. Word-wrap into lines (offset and length into text).
  uint16_t off[MAX_LINES];
  uint8_t len[MAX_LINES];
  int n = 0;
  char buf[100];
  for (const char* p = text; *p && n < MAX_LINES;) {
    int l = 0;
    const char* next = p;
    for (const char* s = p;;) {  // greedy: add words while the line still fits
      const char* w = s;
      while (*w && *w != ' ' && *w != '\n') w++;
      int cand = (int)(w - p);
      if (cand >= (int)sizeof buf) cand = sizeof buf - 1;
      memcpy(buf, p, cand);
      buf[cand] = 0;
      int16_t bx, by;
      uint16_t bw, bh;
      c.getTextBounds(buf, 0, 0, &bx, &by, &bw, &bh);
      if (l && bx + (int)bw > maxw) { next = p + l + 1; break; }  // drop the space at the break
      l = cand;
      if (*w == ' ') { s = w + 1; continue; }
      next = *w == '\n' ? w + 1 : w;
      break;
    }
    off[n] = (uint16_t)(p - text);
    len[n++] = (uint8_t)l;
    p = next;
  }
  // 2. Pages. Several pages: break at a blank line (a paragraph end) in the bottom half of
  // a full page if there is one, and never start a page with a blank line.
  int start[MAX_PAGES + 1], pages = 0;
  const int one = (LAST_ONE - TOP) / LINE + 1, per = (LAST_MANY - TOP) / LINE + 1;
  if (n <= one) {
    start[pages++] = 0;
    start[pages] = n;
  } else {
    for (int i = 0; i < n && pages < MAX_PAGES;) {
      while (i < n && !len[i]) i++;
      if (i >= n) break;
      int end = i + per < n ? i + per : n;
      if (end < n)
        for (int k = end; k > i + per / 2; k--)
          if (!len[k]) { end = k; break; }
      start[pages++] = i;
      i = end;
      start[pages] = end;
    }
  }
  if (page >= pages) page = pages - 1;
  c.setFont(font);  // title() switched it
  for (int i = start[page]; i < start[page + 1]; i++) {
    memcpy(buf, text + off[i], len[i]);
    buf[len[i]] = 0;
    c.setCursor(X, TOP + (i - start[page]) * LINE);
    c.print(buf);
  }
  if (pages > 1) {
    c.setFont(FONT_TINY);
    snprintf(buf, sizeof buf, page + 1 < pages ? "page %u of %d, turn for more" : "page %u of %d", page + 1, pages);
    c.setCursor(X, c.height() - 6);
    c.print(buf);
  }
  return (uint8_t)pages;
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

// D087 (Alec, 2026-12-24): at small sizes (the card history, 16 px) the club's leaves ran
// together and the heart's top notch blurred, so those two are hand-drawn 15 px bitmaps.
const uint8_t SMALL_CLUB[15 * 2] PROGMEM = {  // leaves joined, 1 px notches at the creases
    0x03, 0x80, 0x0F, 0xE0, 0x0F, 0xE0, 0x0F, 0xE0, 0x0F, 0xE0, 0x77, 0xDC, 0xFB, 0xBE, 0xFF, 0xFE, 0xFF, 0xFE, 0xFF, 0xFE, 0x7D, 0x7C, 0x39, 0x38, 0x01, 0x00, 0x03, 0x80, 0x07, 0xC0};
const uint8_t SMALL_HEART[13 * 2] PROGMEM = {  // hollow (red suit), the notch at the top centre
    0x3C, 0x78, 0x66, 0xCC, 0xC3, 0x86, 0xC1, 0x06, 0xC0, 0x06, 0xC0, 0x06, 0x60,
    0x0C, 0x30, 0x18, 0x18, 0x30, 0x0C, 0x60, 0x06, 0xC0, 0x03, 0x80, 0x01, 0x00};

void suit(GFXcanvas1& c, int16_t cx, int16_t cy, int16_t s, uint8_t st) {
  if (s <= 20 && st == 0) { c.drawBitmap(cx - 7, cy - 7, SMALL_CLUB, 15, 15, BLACK); return; }
  if (s <= 20 && st == 2) { c.drawBitmap(cx - 7, cy - 6, SMALL_HEART, 15, 13, BLACK); return; }
  suit_shape(c, cx, cy, s, st, BLACK);
  if (st == 1 || st == 2) {  // red suits hollow: same shape, smaller, in white
    float k = s >= 40 ? 0.12f : 0.2f;
    float in = s * (1 - 2 * k);
    float dy = st == 2 ? s * 0.03f : 0;  // the heart's lobes sit high; keep the rim even
    suit_shape(c, cx, cy - dy, in, st, WHITE);
  }
}

// Segment bits: a top, b top right, c bottom right, d bottom, e bottom left, f top left, g middle.
static uint8_t seg_bits(char ch) {
  static const uint8_t DIG[16] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07,
                                  0x7F, 0x6F, 0x77, 0x7C, 0x39, 0x5E, 0x79, 0x71};
  if (ch >= '0' && ch <= '9') return DIG[ch - '0'];
  if (ch >= 'A' && ch <= 'F') return DIG[10 + ch - 'A'];
  if (ch >= 'a' && ch <= 'f') return DIG[10 + ch - 'a'];
  if (ch == '-') return 0x40;
  return 0;
}

static void seg_h(GFXcanvas1& c, float x1, float x2, float y, float t) {  // pointed ends
  float h = t / 2;
  quad(c, x1 + h, y - h, x2 - h, y - h, x2 - h, y + h, x1 + h, y + h, BLACK);
  c.fillTriangle(lroundf(x1), lroundf(y), lroundf(x1 + h), lroundf(y - h), lroundf(x1 + h), lroundf(y + h), BLACK);
  c.fillTriangle(lroundf(x2), lroundf(y), lroundf(x2 - h), lroundf(y - h), lroundf(x2 - h), lroundf(y + h), BLACK);
}

static void seg_v(GFXcanvas1& c, float x, float y1, float y2, float t) {
  float h = t / 2;
  quad(c, x - h, y1 + h, x + h, y1 + h, x + h, y2 - h, x - h, y2 - h, BLACK);
  c.fillTriangle(lroundf(x), lroundf(y1), lroundf(x - h), lroundf(y1 + h), lroundf(x + h), lroundf(y1 + h), BLACK);
  c.fillTriangle(lroundf(x), lroundf(y2), lroundf(x - h), lroundf(y2 - h), lroundf(x + h), lroundf(y2 - h), BLACK);
}

static int16_t seg_advance(char ch, int16_t h, float wf) {
  if (ch == ':') return h * 3 / 10;
  return (int16_t)(h * wf) + h / 10;  // digit width plus 0.1 h spacing
}

int16_t seg_width(const char* s, int16_t h, float wf) {
  int16_t w = 0;
  for (; *s; s++) w += seg_advance(*s, h, wf);
  return w > 0 ? w - h / 10 : 0;  // no spacing after the last character
}

static void seg_digit(GFXcanvas1& c, char ch, float x, int16_t y, int16_t h, float w, float t, float g) {
  uint8_t b = seg_bits(ch);
  float l = x + t / 2, r = x + w - t / 2, top = y + t / 2, mid = y + h / 2.0f, bot = y + h - t / 2;
  if (b & 0x01) seg_h(c, l + g, r - g, top, t);
  if (b & 0x02) seg_v(c, r, top + g, mid - g, t);
  if (b & 0x04) seg_v(c, r, mid + g, bot - g, t);
  if (b & 0x08) seg_h(c, l + g, r - g, bot, t);
  if (b & 0x10) seg_v(c, l, mid + g, bot - g, t);
  if (b & 0x20) seg_v(c, l, top + g, mid - g, t);
  if (b & 0x40) seg_h(c, l + g, r - g, mid, t);
}

void seg_time(GFXcanvas1& c, const char* s, int16_t y, const SegLayout& L) {
  const float t = fminf(L.h * 0.13f, L.w * 0.28f), g = t * 0.18f;  // as seg_text
  const int16_t d = (int16_t)(t * 1.1f);                          // colon dot size
  int16_t xr = c.width() - L.edge;  // right end of the next character to place
  for (int i = (int)strlen(s) - 1; i >= 0; i--) {
    const char ch = s[i];
    int16_t x;
    if (ch == ':') {
      x = xr - d;
      c.fillRect(x, y + L.h * 3 / 10 - d / 2, d, d, BLACK);
      c.fillRect(x, y + L.h * 7 / 10 - d / 2, d, d, BLACK);
    } else {
      x = xr - L.w;
      seg_digit(c, ch, x, y, L.h, L.w, t, g);
    }
    if (i > 0) xr = x - ((ch == ':' || s[i - 1] == ':') ? L.cgap : L.gap);
  }
}

void text_boxed(GFXcanvas1& c, const char* s, int16_t x, int16_t y, int16_t w0, int16_t h, int16_t sp, int16_t mw) {
  static GFXcanvas1 g(48, 48);
  for (; *s; s++) {
    const int16_t w = *s == 'M' && mw > 0 ? mw : w0;
    const char str[2] = {*s, 0};
    int16_t bx, by;
    uint16_t bw, bh;
    g.setFont(FONT_BIG);
    g.setTextSize(1);
    g.getTextBounds(str, 0, 0, &bx, &by, &bw, &bh);
    g.fillScreen(WHITE);
    g.setTextColor(BLACK);
    g.setCursor(-bx, -by);  // the glyph's ink box at 0, 0
    g.print(str);
    // A and M are symmetric letters: draw the left half (sampled at pixel centres) and
    // mirror it, so they come out symmetric to the pixel at any width (Alec, 0.9.17).
    const bool mirror = *s == 'A' || *s == 'M';
    const int16_t cols = mirror ? (w + 1) / 2 : w;
    if (bw && bh)
      for (int16_t dy = 0; dy < h; dy++)
        for (int16_t dx = 0; dx < cols; dx++) {
          int16_t sx = (int16_t)(((2 * dx + 1) * (int32_t)bw) / (2 * w)), sy = (int16_t)(((2 * dy + 1) * (int32_t)bh) / (2 * h));
          if (g.getPixel(sx, sy)) continue;
          c.drawPixel(x + dx, y + dy, BLACK);
          if (mirror) c.drawPixel(x + w - 1 - dx, y + dy, BLACK);
        }
    x += w + sp;
  }
}

int16_t seg_text(GFXcanvas1& c, const char* s, int16_t x, int16_t y, int16_t h, float wf) {
  const float w = (int16_t)(h * wf);
  const float t = fminf(h * 0.13f, w * 0.28f), g = t * 0.18f;  // thickness, gap
  int16_t x0 = x;
  for (; *s; s++) {
    char ch = *s;
    if (ch == ':') {
      int16_t d = (int16_t)(t * 1.1f), cx = x + (int16_t)(h * 0.1f);
      c.fillRect(cx - d / 2, y + h * 3 / 10 - d / 2, d, d, BLACK);
      c.fillRect(cx - d / 2, y + h * 7 / 10 - d / 2, d, d, BLACK);
    } else {
      seg_digit(c, ch, x, y, h, w, t, g);
    }
    x += seg_advance(ch, h, wf);
  }
  return x - x0;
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

int8_t battery_fill_px(int pct) {
  if (pct < 0) return -1;
  int f = (pct * BATTERY_FILL_MAX + 50) / 100;
  if (pct > 0 && f < 2) f = 2;  // a sliver stays visible until 0%
  return (int8_t)f;
}

void battery_icon(GFXcanvas1& c, int pct, bool usb, bool full, bool low) { battery_icon_fill(c, battery_fill(pct, full), usb, low); }

void battery_icon_fill(GFXcanvas1& c, int8_t fill, bool usb, bool low) {
  // Body 36 x 22 with a 2 px outline, tip on the right; centred in the 44 px title bar
  // (0.9.29: 20% taller than the 18 px of 0.9.21, same width, Alec).
  const int16_t w = 36, h = 22, x = c.width() - 6 - 4 - w, y = 11;
  c.fillRect(x, y, w, h, BLACK);
  c.fillRect(x + 2, y + 2, w - 4, h - 4, WHITE);
  c.fillRect(x + w, y + 6, 4, h - 12, BLACK);
  if (low && !usb) {  // D104: empty, with a bold "!" in the middle
    const int16_t cx = x + w / 2;
    c.fillRect(cx - 2, y + 4, 4, 9, BLACK);   // the stroke
    c.fillRect(cx - 2, y + 15, 4, 3, BLACK);  // the dot
    return;
  }
  if (fill == BATTERY_FILL_FULL) {
    // Charged on USB: full bar and a white check mark, 3 px strokes (Alec, 2026-12-17).
    c.fillRect(x + 4, y + 4, BATTERY_FILL_MAX, h - 8, BLACK);
    const int16_t cx = x + w / 2 - 7, cy = y + h / 2;  // 0.9.40: 1 px higher (Alec)
    for (int t = -1; t <= 1; t++) {
      c.drawLine(cx, cy + t, cx + 4, cy + 4 + t, WHITE);
      c.drawLine(cx + 4, cy + 4 + t, cx + 13, cy - 5 + t, WHITE);
    }
    return;
  }
  if (fill >= 0) {
    c.fillRect(x + 4, y + 4, fill, h - 8, BLACK);
  } else if (!usb) {
    text_at(c, "?", x + 16, y + h / 2 - 4, nullptr);  // built-in 6 x 8 font: y is the top
  }
  if (usb) {
    // Lightning bolt, always black, with a 1 px white border so it stands out on the fill
    // and on the empty part alike (Alec, 2026-12-17; the 0.9.21 bolt was drawn inverted,
    // so a half-full battery showed half a white bolt). 12 x 14 px plus the border fits the
    // 32 x 18 inside of the body without touching the outline.
    // 0.9.27: bolder (the 3 px version looked hollow next to the fill); 0.9.28: narrower,
    // 12 px wide with 5 px strokes (Alec).
    static const char* const BOLT[] = {
      ".....#####..", "....#####...", "...#####....", "..#####.....", ".#####......",
      ".###########", "###########.", "....#####...", "....####....", "...####.....",
      "...###......", "..###.......", "..##........", ".##.........",
    };
    constexpr int BW = 12, BH = 14;  // 0.9.29: 14 tall with the taller body
    const int16_t bx = x + w / 2 - BW / 2, by = y + (h - BH) / 2;
    auto on = [&](int r, int k) { return r >= 0 && r < BH && k >= 0 && k < BW && BOLT[r][k] == '#'; };
    for (int r = -1; r <= BH; r++)  // border: every pixel next to the bolt (8 neighbours)
      for (int k = -1; k <= BW; k++) {
        if (on(r, k)) continue;
        bool near = false;
        for (int dr = -1; dr <= 1 && !near; dr++)
          for (int dk = -1; dk <= 1; dk++)
            if (on(r + dr, k + dk)) { near = true; break; }
        if (near) c.drawPixel(bx + k, by + r, WHITE);
      }
    for (int r = 0; r < BH; r++)
      for (int k = 0; k < BW; k++)
        if (on(r, k)) c.drawPixel(bx + k, by + r, BLACK);
  }
}

void status(GFXcanvas1& c, bool battery_low) {
  if (!battery_low) return;
  // D104: the low battery icon (empty with "!") top right, on a white patch so it reads
  // over a simulation; the same icon the menus show.
  c.fillRect(c.width() - 52, 6, 50, 32, WHITE);
  battery_icon_fill(c, 0, false, true);
}
}  // namespace draw
