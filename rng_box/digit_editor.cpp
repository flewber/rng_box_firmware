#include "digit_editor.h"
#include "draw.h"

void DigitEditor::begin(uint32_t value, uint8_t digits, bool with_reset, const char* save_label) {
  save_label_ = save_label;
  n_ = digits > MAX_DIGITS ? MAX_DIGITS : digits;
  for (int i = n_ - 1; i >= 0; i--) { d_[i] = value % 10; value /= 10; }
  cur_ = 0;
  reset_ = with_reset;
}

uint32_t DigitEditor::value() const {
  uint32_t v = 0;
  for (uint8_t i = 0; i < n_; i++) v = v * 10 + d_[i];
  return v;
}

DigitEditor::Result DigitEditor::on_event(Event e) {
  switch (e) {
    case Event::TurnCW:
    case Event::TurnCCW: {
      int step = e == Event::TurnCW ? 1 : -1;
      if (cur_ < n_) d_[cur_] = (d_[cur_] + 10 + step) % 10;
      else if (reset_) cur_ = step > 0 ? n_ + 1 : n_;  // D039: CW right to [Reset], CCW left to [Save]
      break;
    }
    case Event::Click:
      if (cur_ < n_) cur_++;
      else return cur_ == n_ ? Result::Saved : Result::Reset;
      break;
    case Event::Back:
      if (cur_ == 0) return Result::Cancelled;
      cur_ = cur_ > n_ ? n_ - 1 : cur_ - 1;  // from Reset or Save back to the last digit
      break;
    default:
      break;  // Action does nothing while editing
  }
  return Result::Editing;
}

void DigitEditor::render(GFXcanvas1& c, const char* title, const char* hint) const {
  draw::title(c, title);
  const int16_t bw = 34, gap = 5, bh = 50, y = 80;
  const int16_t total = n_ * bw + (n_ - 1) * gap;
  int16_t x = (c.width() - total) / 2;
  char s[2] = {0, 0};
  for (uint8_t i = 0; i < n_; i++, x += bw + gap) {
    s[0] = '0' + d_[i];
    draw::button(c, s, x, y, bw, bh, i == cur_);
    if (i == cur_) c.fillRect(x + 6, y + bh + 5, bw - 12, 4, draw::BLACK);  // cursor bar
  }
  const int16_t by = 170, bwid = 110, bht = 40;
  if (reset_) {
    draw::button(c, save_label_, c.width() / 2 - bwid - 10, by, bwid, bht, cur_ == n_);
    draw::button(c, "Reset", c.width() / 2 + 10, by, bwid, bht, cur_ == n_ + 1);
  } else {
    draw::button(c, save_label_, (c.width() - bwid) / 2, by, bwid, bht, cur_ == n_);
  }
  if (hint) draw::text_centered(c, hint, 250, draw::FONT_SMALL);
  draw::text_centered(c, "turn: change   click: next", 285, draw::FONT_SMALL);
}
