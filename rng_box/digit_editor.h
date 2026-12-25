// Digit-by-digit number editor (ui-spec section 3: 1 in N). D040 (Alec, 2026-12-18):
// the dial moves a cursor along the digit places and then the buttons ([Save] and
// optionally [Reset]): clockwise right, counter-clockwise left (D039). Click on a digit
// opens a wheel of 0 to 9 over that place, looping both ways; clockwise moves down to the
// next higher digit (9 wraps to 0). Click locks the digit in and closes the wheel, leaving
// the cursor on that place; Back closes the wheel unchanged. Click on a button activates
// it. Back with no wheel open cancels the editor.
#pragma once
#include <Adafruit_GFX.h>
#include "input.h"

class DigitEditor {
 public:
  enum class Result : uint8_t { Editing, Saved, Reset, Cancelled };
  // save_label: the button after the last digit.
  // point (D105): a decimal point is drawn after this many digits (0: none); value() is
  // still the plain digit string (3.30 V entered as 330).
  void begin(uint32_t value, uint8_t digits, bool with_reset, const char* save_label = "Save", uint8_t point = 0);
  Result on_event(Event e);
  uint32_t value() const;
  void render(GFXcanvas1& c, const char* title, const char* hint) const;

 private:
  static constexpr uint8_t MAX_DIGITS = 9;
  uint8_t d_[MAX_DIGITS] = {};
  uint8_t n_ = 0, cur_ = 0;  // cur_ < n_: a digit; n_: Save; n_ + 1: Reset
  bool reset_ = false;
  bool wheel_ = false;       // the 0 to 9 wheel is open over digit cur_
  uint8_t wheel_v_ = 0;      // the digit the wheel points at
  const char* save_label_ = "Save";
  uint8_t point_ = 0;
  int16_t digit_x(int16_t x0, uint8_t i) const;
};
