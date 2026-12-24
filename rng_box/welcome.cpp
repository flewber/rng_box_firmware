#include "welcome.h"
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
  text_mid(c, "Action button", W / 2, 102, draw::FONT_SMALL);
  text_mid(c, "flips a coin", W / 2, 124, draw::FONT_TINY);

  // Back: below the screen, on the left.
  const int16_t bx = 78;
  bitmap2x(c, bx - ICON_BACK_W, 160, ICON_BACK, ICON_BACK_W, ICON_BACK_H);
  text_mid(c, "Back", bx, 224, draw::FONT_SMALL);
  text_mid(c, "goes back", bx, 246, draw::FONT_TINY);

  // The dial: below the screen, on the right. Turn it to move, click it to choose.
  const int16_t dx = 318;
  bitmap2x(c, dx - 5 - 2 * ICON_CCW_W, 146, ICON_CCW, ICON_CCW_W, ICON_CCW_H);
  bitmap2x(c, dx + 5, 146, ICON_CW, ICON_CW_W, ICON_CW_H);
  text_mid(c, "Turn: move", dx, 218, draw::FONT_SMALL);
  c.drawBitmap(dx - 84, 224, ICON_CLICK, ICON_CLICK_W, ICON_CLICK_H, draw::BLACK);
  draw::text_at(c, "Click: pick", dx - 56, 252, draw::FONT_SMALL);

  c.drawFastHLine(0, 266, W, draw::BLACK);
  c.drawFastHLine(0, 267, W, draw::BLACK);
  text_mid(c, "Click the dial to continue", W / 2, 292, draw::FONT_SMALL);
}
// T044: what the panel shows while the box sits wrapped, the SHIM switched off: the
// emblem small, and the one thing to do.
void draw_begin(GFXcanvas1& c) {
  draw::clear(c);
  draw::emblem(c, c.width() / 2 - draw::EMBLEM_TIP_X / 2, 22, 2);
  text_mid(c, BEGIN_LINE_1, c.width() / 2, 176, draw::FONT_MED);
  text_mid(c, BEGIN_LINE_2, c.width() / 2, 214, draw::FONT_MED);
  text_mid(c, BEGIN_LINE_3, c.width() / 2, 252, draw::FONT_MED);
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
  text_mid(c, "Click the dial for the menu", c.width() / 2, 292, draw::FONT_SMALL);
}
}  // namespace welcome
