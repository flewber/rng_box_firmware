// First-use welcome (D054): in locked demo mode, the first input shows the "Created by
// Alec" splash and then this controls page, which only a dial click closes (it teaches the
// click). Shown once; Convert to locked demo mode arms it again.
#pragma once
#include <Adafruit_GFX.h>

namespace welcome {
// The controls page: Action (top of the case), Back (below the screen, left), the dial
// (below the screen, right: turn and click), and "Click the dial to start".
void draw_controls(GFXcanvas1& c);
}  // namespace welcome
