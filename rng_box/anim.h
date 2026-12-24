// Life-like animation demos (T028, Alec's request 2026-12-10): Settings > Demos, after the
// Life name reveals. Each one starts from TRNG bits (D018, D019: no PRNG) and advances one
// step per panel update.
#pragma once
#include <Adafruit_GFX.h>

namespace anim {
constexpr uint8_t COUNT = 8;  // 6: Merry Christmas (a demo, D073), 7: Stock ticker (D074)
const char* title(uint8_t i);            // menu line
const char* caption(uint8_t i);          // one line shown for a few seconds at the start
const char* info(uint8_t i);             // info page text: the rule, how cells are made (T032)
void start(uint8_t i);                   // new random start
bool frame(uint8_t i);                   // advance one panel update; false: nothing changed
void render(uint8_t i, GFXcanvas1& c);   // draws on a white canvas
bool take_full_request();
// D093: ms since the running rule demo stopped changing (its grid repeated); 0 while it changes.
uint32_t settled_ms();               // true once after a demo asks for a full refresh (new maze)
bool has_settings(uint8_t i);            // true: the demo has its own settings page (gear)
// The metadata on the simulation strip (T042): "gen 1,234" for the rule demos and Forest
// fire, "1,234 cells" for Crystal growth, "carving" / "solving" / "solved" for the maze.
void meta(uint8_t i, char* out, size_t n);
//            // true: the demo has its own settings page (gear)
}  // namespace anim
