// Life-like animation demos (T028, Alec's request 2026-12-10): Settings > Demos, after the
// Life name reveals. Each one starts from TRNG bits (D018, D019: no PRNG) and advances one
// step per panel update.
#pragma once
#include <Adafruit_GFX.h>

namespace anim {
constexpr uint8_t COUNT = 8;
const char* title(uint8_t i);            // menu line
const char* caption(uint8_t i);          // one line shown for a few seconds at the start
void start(uint8_t i);                   // new random start
bool frame(uint8_t i);                   // advance one panel update; false: nothing changed
void render(uint8_t i, GFXcanvas1& c);   // draws on a white canvas
}  // namespace anim
