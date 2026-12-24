#include "welcome.h"
#include <math.h>
#include "draw.h"
#include "panel_icons.h"

namespace welcome {
namespace {
// A front-panel icon at twice its size, so it reads at arm's length.
void bitmap2x(GFXcanvas1& c, int16_t x, int16_t y, const uint8_t* bmp, int16_t w, int16_t h) {
  const int16_t bw = (w + 7) / 8;
  for (int16_t j = 0; j < h; j++)
    for (int16_t i = 0; i < w; i++)
      if (pgm_read_byte(&bmp[j * bw + i / 8]) & (0x80 >> (i & 7))) c.fillRect(x + 2 * i, y + 2 * j, 2, 2, draw::BLACK);
}

void text_mid(GFXcanvas1& c, const char* s, int16_t cx, int16_t baseline, const GFXfont* f) {
  int16_t x1, y1;
  uint16_t w, h;
  c.setFont(f);
  c.getTextBounds(s, 0, baseline, &x1, &y1, &w, &h);
  draw::text_at(c, s, cx - (int16_t)w / 2 - x1, baseline, f);
}
}  // namespace

void draw_controls(GFXcanvas1& c) {
  draw::clear(c);
  const int16_t W = c.width();
  // Action: the arcade button on top of the case, straight above the screen.
  draw::arrow_up(c, W / 2, 4);
  text_mid(c, "Configurable Action button", W / 2, 102, draw::FONT_SMALL);  // D070

  // Back: below the screen, on the left.
  const int16_t bx = 78;
  bitmap2x(c, bx - ICON_BACK_W, 160, ICON_BACK, ICON_BACK_W, ICON_BACK_H);
  text_mid(c, "Back", bx, 224, draw::FONT_SMALL);

  // The dial: below the screen, on the right. Turn it to move, click it to choose.
  const int16_t dx = 318;
  bitmap2x(c, dx - 5 - 2 * ICON_CCW_W, 146, ICON_CCW, ICON_CCW_W, ICON_CCW_H);
  bitmap2x(c, dx + 5, 146, ICON_CW, ICON_CW_W, ICON_CW_H);
  text_mid(c, "Turn: move", dx, 218, draw::FONT_SMALL);
  c.drawBitmap(dx - 94, 224, ICON_CLICK, ICON_CLICK_W, ICON_CLICK_H, draw::BLACK);
  draw::text_at(c, "Click: select", dx - 66, 252, draw::FONT_SMALL);

  c.drawFastHLine(0, 266, W, draw::BLACK);
  c.drawFastHLine(0, 267, W, draw::BLACK);
  text_mid(c, "Click the stick to continue", W / 2, 292, draw::FONT_SMALL);
}
// T044: what the panel shows while the box sits wrapped, the SHIM switched off: the
// emblem small, and the one thing to do.
void draw_begin(GFXcanvas1& c) {
  draw::clear(c);
  draw::emblem(c, c.width() / 2 - draw::EMBLEM_TIP_X / 2, 16, 2);
  const char* const L[] = {"Power on the box by", "clicking the Reset", "button on the back", "of the box"};
  int16_t y = 160;
  for (const char* l : L) { text_mid(c, l, c.width() / 2, y, draw::FONT_MED); y += 38; }
}

// D065: the first page after power-on. The dial sits below the screen on the right.
void draw_start(GFXcanvas1& c) {
  draw::clear(c);
  text_mid(c, "Click the", 170, 90, draw::FONT_MED);
  text_mid(c, "navigation stick", 170, 130, draw::FONT_MED);
  text_mid(c, "to begin", 170, 170, draw::FONT_MED);
  // D072: a thick arrow down to the stick, which sits below the screen at about x 316
  // (Alec's photo, 2026-12-24; the controls page draws the dial there too).
  const float x0 = 262, y0 = 192, x1 = 316, y1 = 292;
  const float dx = x1 - x0, dy = y1 - y0, L = sqrtf(dx * dx + dy * dy), ux = dx / L, uy = dy / L;
  const float hx = x1 - ux * 26, hy = y1 - uy * 26;  // base of the head
  const float w = 3.5f;  // half the shaft width: a filled quad (no gaps along a slanted line)
  const int16_t ax = (int16_t)(x0 - uy * w), ay = (int16_t)(y0 + ux * w), bx = (int16_t)(x0 + uy * w), by = (int16_t)(y0 - ux * w);
  const int16_t cx = (int16_t)(hx - uy * w), cy = (int16_t)(hy + ux * w), ex = (int16_t)(hx + uy * w), ey = (int16_t)(hy - ux * w);
  c.fillTriangle(ax, ay, bx, by, cx, cy, draw::BLACK);
  c.fillTriangle(bx, by, cx, cy, ex, ey, draw::BLACK);
  c.fillTriangle((int16_t)x1, (int16_t)y1, (int16_t)(hx - uy * 14), (int16_t)(hy + ux * 14),
                 (int16_t)(hx + uy * 14), (int16_t)(hy - ux * 14), draw::BLACK);
}

// T044: the last intro page, before the main menu.
void draw_overview(GFXcanvas1& c) {
  draw::clear(c);
  draw::title(c, "Inside this box");
  const int16_t X = 12;
  const char* const LINES[] = {
      "Every random result on this box",
      "comes from the true random",
      "number generator in its chip,",
      "which turns electrical noise",
      "into bits.",
      "",
      "No pseudo-random algorithm.",
      "No Wi-Fi, no Bluetooth.",
      "Some features start locked.",
  };
  int16_t y = 72;
  for (const char* l : LINES) { if (*l) draw::text_at(c, l, X, y, draw::FONT_SMALL); y += *l ? 24 : 8; }
  c.drawFastHLine(0, 266, c.width(), draw::BLACK);
  c.drawFastHLine(0, 267, c.width(), draw::BLACK);
  text_mid(c, "Click the stick for the menu", c.width() / 2, 292, draw::FONT_SMALL);
}
}  // namespace welcome
