// Shared drawing helpers so every screen looks the same. Colors: 1 = white, 0 = black.
#pragma once
#include <Adafruit_GFX.h>

namespace draw {
constexpr uint16_t WHITE = 1, BLACK = 0;
extern const GFXfont* const FONT_SMALL;  // 12 pt
extern const GFXfont* const FONT_MED;    // 18 pt
extern const GFXfont* const FONT_BIG;    // 24 pt
extern const GFXfont* const FONT_TINY;   // 9 pt, for running text (info pages)

void clear(GFXcanvas1& c);
// 50% grey (0.9.45): a 1 px checkerboard over the rectangle. Drawn on the display canvas
// it is also marked in the display's grey mask, so a full refresh lays it down with a
// follow-up partial refresh: on this panel a checkerboard written by a partial refresh
// looks like an even grey, written by a full refresh like a crisp checkerboard (Alec,
// 2026-12-18: the maze flood looked grey, the firebreak did not). Use it for every grey.
void grey(GFXcanvas1& c, int16_t x, int16_t y, int16_t w, int16_t h);
void text_at(GFXcanvas1& c, const char* s, int16_t x, int16_t baseline, const GFXfont* f);
void text_centered(GFXcanvas1& c, const char* s, int16_t baseline, const GFXfont* f, uint8_t size = 1);
// right: px kept free at the right end of the title bar (battery icon on menu screens).
void title(GFXcanvas1& c, const char* s, int16_t right = 0);
// Battery icon in the title bar, top-right (D032): fill = pct (0..100; -1 unknown: "?"),
// a lightning bolt inside it on USB. TITLE_ICON_W = title() right margin it needs.
constexpr int16_t TITLE_ICON_W = 50;
// full (on USB and charged): a full bar with a check mark in place of the bolt.
// low (D104): on battery under the warning voltage: an empty battery with a "!" inside.
void battery_icon(GFXcanvas1& c, int pct, bool usb, bool full = false, bool low = false);
// The same icon from its fill in px (0..BATTERY_FILL_MAX, -1 unknown), so a standby frame
// can be redrawn exactly from the panel tag after a cold boot.
constexpr int8_t BATTERY_FILL_MAX = 28;
constexpr int8_t BATTERY_FILL_FULL = 30;  // the "on USB, charged" icon (fits the 5-bit panel tag)
int8_t battery_fill_px(int pct);
inline int8_t battery_fill(int pct, bool full) { return full ? BATTERY_FILL_FULL : battery_fill_px(pct); }
void battery_icon_fill(GFXcanvas1& c, int8_t fill, bool usb, bool low = false);
// Vertical list; the selected item gets a black rectangular border (ui-spec section 3).
// sel outside 0..n-1 highlights nothing.
// box_w: width of the highlight box (default leaves room for the gear on the right).
// Menus (D049: one look everywhere). Rows are 34 px with a double-line cursor box, full width
// unless box_w says otherwise. Longer lists scroll with up and down arrows (D046, D047).
constexpr int16_t MENU_TOP = 52;       // first row, just under the title rule
constexpr int16_t MENU_FOOTER_Y = 268; // footer rule; the footer line sits below it
void menu(GFXcanvas1& c, const char* const* items, uint8_t n, int sel, int16_t top = MENU_TOP,
          int16_t box_w = -1, int16_t bottom = -1);
// A whole menu page: title, the list from MENU_TOP, and an optional one-line footer (a hint or
// a status message) under a rule at the bottom. Use this for every menu or settings page.
void menu_page(GFXcanvas1& c, const char* title_text, const char* const* items, uint8_t n, int sel,
               const char* footer = nullptr);
// A row whose text starts with DEV (0.9.69, T042, Alec 2026-12-24) gets a wrench at the right
// end of its box: the row is only there in developer mode (and the Developer mode row itself).
// The mark is not drawn; the text gets 24 px less room.
constexpr char DEV = '\x01';
void wrench_icon(GFXcanvas1& c, int16_t x, int16_t y);  // 18 x 18 px, top-left at (x, y)
// Pass LOCKED (this exact pointer) as a menu or pop-up item to draw a locked row: a
// padlock, "LOCKED", a padlock (D035).
extern const char* const LOCKED;
void lock_icon(GFXcanvas1& c, int16_t x, int16_t baseline);  // 14 x 18 px, bottom on the baseline
// "<lock> LOCKED <lock>" centred on the screen, text baseline at y.
void locked_centered(GFXcanvas1& c, int16_t baseline);
// Unlock code inputs (D038), centred on (cx, cy), about 26 px: 'R' clockwise arrow,
// 'L' counter-clockwise arrow, 'A' the Action button.
void input_icon(GFXcanvas1& c, int16_t cx, int16_t cy, char kind);
// Alec's emblem (D017), drawn at `scale` (1 = 200 x 200 px, 2 = 100 x 100) from (x, y).
void emblem(GFXcanvas1& c, int16_t x, int16_t y, uint8_t scale = 1);
// The emblem (full size) with the point at its top on the screen's centre line (Alec,
// 2026-12-17): that point is at x 85.5 of the 200 px bitmap, not at its middle.
constexpr int16_t EMBLEM_TIP_X = 86;
inline void emblem_centered(GFXcanvas1& c, int16_t y) { emblem(c, c.width() / 2 - EMBLEM_TIP_X, y, 1); }
// Pop-up list drawn over the current screen (Settings > Action, Life settings): up to 7
// rows, scroll bar when longer, cursor box on sel, a dot on the saved choice (mark; -1 none).
void popup(GFXcanvas1& c, const char* const* items, uint8_t n, uint8_t sel, int mark);
void gear(GFXcanvas1& c, bool selected);   // always bottom-right
// Information icon (an "i" in a circle, T032), same size and selection box as the gear.
// above_gear: sits right above the gear; otherwise in the gear's bottom-right corner.
// Clears its own 58 x 58 square first.
void info_icon(GFXcanvas1& c, bool selected, bool above_gear);
// A page of word-wrapped running text under a title (info pages, T032). '\n' ends a
// line ("\n\n" leaves a blank one). Draws page `page` (0-based) and returns how many
// pages the text takes; with more than one, a footer shows "page 1 of 2".
// big: 12 pt text with wider lines (short pages, e.g. the unlock messages).
uint8_t text_page(GFXcanvas1& c, const char* title_s, const char* text, uint8_t page, bool big = false);
// Simulation strip (0.9.69, T042, Alec 2026-12-24): the one line of text over a running
// simulation (Life and every animation): the name on the left, one piece of metadata
// ("gen 1,234") on the right, in a 30 px white bar along the bottom. right: px kept free at
// the right end for the gear / info icon column (0 = full width).
constexpr int16_t SIM_STRIP_H = 30;
void sim_strip(GFXcanvas1& c, const char* name, const char* meta, int16_t right);
// A push button: label in a box; selected = thick border (same as the menu highlight).
void button(GFXcanvas1& c, const char* label, int16_t x, int16_t y, int16_t w, int16_t h, bool selected);
// Die face with pips, top-left at (x, y), size x size px, value 1..6.
void die(GFXcanvas1& c, int16_t x, int16_t y, int16_t size, uint8_t value);
// Card suit symbol centred on (cx, cy), about s px tall. suit: 0 clubs, 1 diamonds,
// 2 hearts, 3 spades. Red suits (diamonds, hearts) are drawn hollow: the panel is black
// and white only, and hollow vs solid tells the colours apart.
void suit(GFXcanvas1& c, int16_t cx, int16_t cy, int16_t s, uint8_t suit);
// Seven-segment text (clock faces): 0-9, A-F (a-f), '-', ' ', ':'. Top-left at (x, y),
// digit height h, digit width wf x h (0.5 = normal, smaller = condensed). Returns the width
// drawn; seg_width() measures without drawing.
int16_t seg_text(GFXcanvas1& c, const char* s, int16_t x, int16_t y, int16_t h, float wf = 0.5f);
int16_t seg_width(const char* s, int16_t h, float wf = 0.5f);
// Clock digits with explicit spacing (Clock settings > Digit layout): digit height h and
// width w, gap between two digits, gap between a digit and the colon (each side), and
// the gap from the last digit to the right screen edge. Laid out from the right, so the
// colon and minutes stay put when a leading hour digit comes or goes.
struct SegLayout { int16_t h, w, gap, cgap, edge; };
void seg_time(GFXcanvas1& c, const char* s, int16_t y, const SegLayout& L);
// Text with each letter stretched to a w x h box (from the 24 pt font), letters sp apart,
// top-left at x, y. For the clock's AM / PM mark, whose size is a setting.
// mw: width of any M (its own setting); -1 = w.
void text_boxed(GFXcanvas1& c, const char* s, int16_t x, int16_t y, int16_t w, int16_t h, int16_t sp, int16_t mw = -1);
// 1234567 -> "1,234,567"
void with_commas(char* out, size_t n, uint32_t v);
void arrow_up(GFXcanvas1& c, int16_t cx, int16_t tip_y);
// Status overlay drawn on every screen. battery_low is passed in (not read here) so a
// screen re-rendered after a cold boot comes out identical.
void status(GFXcanvas1& c, bool battery_low);
}  // namespace draw
