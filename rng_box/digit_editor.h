// Digit-by-digit number editor (ui-spec section 3: 1 in N; reused for unlock codes, T018).
// Dial turn changes the digit under the cursor; click moves to the next digit; after the
// last digit the cursor reaches the buttons ([Save] and optionally [Reset]), where turn
// moves between them and click activates. Back moves the cursor left; Back on the first
// digit cancels.
#pragma once
#include <Adafruit_GFX.h>
#include "input.h"

class DigitEditor {
 public:
  enum class Result : uint8_t { Editing, Saved, Reset, Cancelled };
  // save_label: the button after the last digit ("Save"; "Unlock" for codes).
  void begin(uint32_t value, uint8_t digits, bool with_reset, const char* save_label = "Save");
  Result on_event(Event e);
  uint32_t value() const;
  void render(GFXcanvas1& c, const char* title, const char* hint) const;

 private:
  static constexpr uint8_t MAX_DIGITS = 9;
  uint8_t d_[MAX_DIGITS] = {};
  uint8_t n_ = 0, cur_ = 0;  // cur_ < n_: a digit; n_: Save; n_ + 1: Reset
  bool reset_ = false;
  const char* save_label_ = "Save";
};
