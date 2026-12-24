// First-use welcome (D054): in locked demo mode, the first input shows the "Created by
// Alec" splash and then this controls page, which only a dial click closes (it teaches the
// click). Shown once; Enter locked mode arms it again. T044 adds the begin page and the
// overview page.
#pragma once
#include <Adafruit_GFX.h>

namespace welcome {
// The controls page: Action (top of the case), Back (below the screen, left), the dial
// (below the screen, right: turn and click), and "Click the dial to start".
// footer: the line under the rule (D096: the About menu reuses both pages with its own).
void draw_controls(GFXcanvas1& c, const char* footer = "Click the stick to continue");
// T044 (0.9.69): the page the box is wrapped with, and the overview page after the controls.
// D065 (Alec, 2026-12-24): the begin page names the Reset button, and power-on first shows
// a page asking for a dial click, with an arrow to the dial (bottom right), so Kevin is
// looking at the screen when the splash comes up.
void draw_begin(GFXcanvas1& c);
void draw_start(GFXcanvas1& c);
void draw_overview(GFXcanvas1& c, const char* footer = "Click the stick for the menu");
}  // namespace welcome
