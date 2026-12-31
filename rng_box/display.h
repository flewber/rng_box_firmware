// E-paper output and the refresh scheduler (D015).
// Screens render into display_canvas() (rotation 2, 1 = white, 0 = black), then call
// display_present(). The module remembers the frame on the panel ("shown") and does a
// partial refresh by writing shown into the old-frame RAM (0x26) and the new frame into
// 0x24 (T002 method). The panel is hibernated right after every update (T016).
// Fast full refresh only: the normal full refresh (0xF7) hangs on this panel (T001).
#pragma once
#include <Adafruit_GFX.h>

enum class Refresh : uint8_t {
  Auto,    // partial; full only if the shown frame is unknown or the UI partial limit hits
  Full,    // fast full refresh (new Life seed, leaving Life, hourly clock, storage white)
  NoFull,  // animation frame: partial unless the shown frame is unknown (D015, Life)
};

void display_begin();
// Just before the latch cuts the power, with the panel already hibernated: every line to the
// panel low (Q56). Restore if the box turns out to stay on.
void display_settle();  // waits out the Wait before power off setting, counted from the last update
void display_lines_low();
void display_lines_restore();
GFXcanvas1& display_canvas();  // render target for the next frame
// Where draw::grey() drew grey on display_canvas() for the next frame (black = grey); a
// full refresh draws those areas white and adds the grey with a partial right after.
GFXcanvas1& display_grey_mask();

// After a cold boot the controller RAM is lost. If the caller can re-render exactly what
// the panel shows, it draws it into display_shown_canvas() and marks it valid; otherwise
// the next update is a full refresh.
GFXcanvas1& display_shown_canvas();
void display_set_shown_valid(bool valid);

// Sends display_canvas() to the panel. Returns true if a full refresh was used.
// Skips the update entirely if the frame equals what is already shown.
bool display_present(Refresh hint);
// T036 bench: draw the 4-grey test frame (4-grey full refresh); returns its time in ms.
uint32_t display_grey_test();
// True when the next Auto update would be a full refresh (UI partial limit reached). An
// animation uses it to follow its last (partial) frame with a full refresh of that frame.
bool display_full_due();
