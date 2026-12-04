// Shared drawing helpers so every screen looks the same. Colors: 1 = white, 0 = black.
#pragma once
#include <Adafruit_GFX.h>

namespace draw {
constexpr uint16_t WHITE = 1, BLACK = 0;
extern const GFXfont* const FONT_SMALL;  // 12 pt
extern const GFXfont* const FONT_MED;    // 18 pt
extern const GFXfont* const FONT_BIG;    // 24 pt

void clear(GFXcanvas1& c);
void text_at(GFXcanvas1& c, const char* s, int16_t x, int16_t baseline, const GFXfont* f);
void text_centered(GFXcanvas1& c, const char* s, int16_t baseline, const GFXfont* f, uint8_t size = 1);
void title(GFXcanvas1& c, const char* s);
// Vertical list; the selected item gets a black rectangular border (ui-spec section 3).
// sel outside 0..n-1 highlights nothing.
void menu(GFXcanvas1& c, const char* const* items, uint8_t n, int sel, int16_t top);
void gear(GFXcanvas1& c, bool selected);   // always bottom-right
void arrow_up(GFXcanvas1& c, int16_t cx, int16_t tip_y);
// Status overlay drawn on every screen. battery_low is passed in (not read here) so a
// screen re-rendered after a cold boot comes out identical.
void status(GFXcanvas1& c, bool battery_low);
}  // namespace draw
