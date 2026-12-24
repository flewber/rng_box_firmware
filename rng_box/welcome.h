// First-use welcome (D054): in locked demo mode, the first input shows the "Created by
// Alec" splash and then this controls page, which only a dial click closes (it teaches the
// click). Shown once; Enter locked mode arms it again. T044 adds the begin page and the
// overview page.
#pragma once
#include <Adafruit_GFX.h>

namespace welcome {
// The controls page: Action (top of the case), Back (below the screen, left), the dial
// (below the screen, right: turn and click), and "Click the dial to start".
void draw_controls(GFXcanvas1& c);
// T044 (0.9.69): the page the box is wrapped with, and the overview page after the controls.
// The begin text names the SHIM power button; wording waits on Alec (where the button is).
constexpr const char* BEGIN_LINE_1 = "Press the power button";
constexpr const char* BEGIN_LINE_2 = "on the back of the box";
constexpr const char* BEGIN_LINE_3 = "to begin";
void draw_begin(GFXcanvas1& c);
void draw_overview(GFXcanvas1& c);
}  // namespace welcome
