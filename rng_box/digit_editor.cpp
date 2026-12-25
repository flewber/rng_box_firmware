#include "digit_editor.h"
#include "draw.h"

void DigitEditor::begin(uint32_t value, uint8_t digits, bool with_reset, const char* save_label, uint8_t point) {
  save_label_ = save_label;
  point_ = point < digits ? point : 0;
  n_ = digits > MAX_DIGITS ? MAX_DIGITS : digits;
  for (int i = n_ - 1; i >= 0; i--) { d_[i] = value % 10; value /= 10; }
  cur_ = 0;
  reset_ = with_reset;
  wheel_ = false;
}

uint32_t DigitEditor::value() const {
  uint32_t v = 0;
  for (uint8_t i = 0; i < n_; i++) v = v * 10 + d_[i];
  return v;
}

DigitEditor::Result DigitEditor::on_event(Event e) {
  const bool cw = e == Event::TurnCW, ccw = e == Event::TurnCCW;
  if (wheel_) {
    if (cw) wheel_v_ = (wheel_v_ + 1) % 10;       // down the wheel: higher, 9 wraps to 0
    else if (ccw) wheel_v_ = (wheel_v_ + 9) % 10;  // up: lower, 0 wraps to 9
    else if (e == Event::Click) { d_[cur_] = wheel_v_; wheel_ = false; }
    else if (e == Event::Back) wheel_ = false;
    return Result::Editing;  // Action does nothing while editing
  }
  const uint8_t last = reset_ ? n_ + 1 : n_;
  if (cw && cur_ < last) cur_++;
  else if (ccw && cur_ > 0) cur_--;
  else if (e == Event::Click) {
    if (cur_ < n_) { wheel_ = true; wheel_v_ = d_[cur_]; }
    else return cur_ == n_ ? Result::Saved : Result::Reset;
  } else if (e == Event::Back) return Result::Cancelled;
  return Result::Editing;
}

constexpr int16_t POINT_W = 14;  // extra room for the decimal point (D105)
int16_t DigitEditor::digit_x(int16_t x0, uint8_t i) const {
  return x0 + i * (34 + 5) + (point_ && i >= point_ ? POINT_W : 0);
}

void DigitEditor::render(GFXcanvas1& c, const char* title, const char* hint) const {
  draw::title(c, title);
  const int16_t bw = 34, gap = 5, bh = 50, y = 80;
  const int16_t total = n_ * bw + (n_ - 1) * gap + (point_ ? POINT_W : 0);
  const int16_t x0 = (c.width() - total) / 2;
  char s[2] = {0, 0};
  if (point_) {  // D105: the decimal point, on the digits' baseline
    const int16_t px = digit_x(x0, point_) - gap / 2 - POINT_W / 2 - 3;
    c.fillRect(px, y + bh - 12, 6, 6, draw::BLACK);
  }
  for (uint8_t i = 0; i < n_; i++) {
    const int16_t x = digit_x(x0, i);
    s[0] = '0' + d_[i];
    draw::button(c, s, x, y, bw, bh, i == cur_);
    if (i == cur_ && !wheel_) c.fillRect(x + 6, y + bh + 5, bw - 12, 4, draw::BLACK);  // cursor bar
  }
  const int16_t by = 170, bwid = 110, bht = 40;
  if (reset_) {
    draw::button(c, save_label_, c.width() / 2 - bwid - 10, by, bwid, bht, cur_ == n_);
    draw::button(c, "Reset", c.width() / 2 + 10, by, bwid, bht, cur_ == n_ + 1);
  } else {
    draw::button(c, save_label_, (c.width() - bwid) / 2, by, bwid, bht, cur_ == n_);
  }
  if (hint) draw::text_centered(c, hint, 250, draw::FONT_SMALL);
  draw::text_centered(c, wheel_ ? "turn: digit   click: set" : "turn: move   click: edit", 285, draw::FONT_SMALL);
  if (!wheel_) return;
  // The wheel: a column over the chosen place, the chosen digit in the middle row on the
  // place itself, two neighbours above and below (wrapping), one row more each way faded
  // by size.
  const int16_t row = 34, cx = digit_x(x0, cur_), mid = y;  // middle row = the place
  const int16_t wx = cx - 8, ww = bw + 16, top = mid - 2 * row - 6, wh = 5 * row + 2;
  c.fillRect(wx - 3, top - 3, ww + 6, wh + 6, draw::WHITE);
  for (int k = 0; k < 3; k++) c.drawRect(wx - k, top - k, ww + 2 * k, wh + 2 * k, draw::BLACK);
  for (int r = -2; r <= 2; r++) {
    const uint8_t v = (uint8_t)((wheel_v_ + 10 + r) % 10);
    s[0] = '0' + v;
    const int16_t ry = mid + r * row;
    if (r == 0) draw::button(c, s, cx, ry, bw, bh - 10, true);
    else {
      int16_t bx, bby;
      uint16_t tw, th;
      const GFXfont* f = (r == -1 || r == 1) ? draw::FONT_SMALL : draw::FONT_TINY;
      c.setFont(f);
      c.setTextSize(1);
      c.getTextBounds(s, 0, 0, &bx, &bby, &tw, &th);
      draw::text_at(c, s, cx + (bw - (int16_t)tw) / 2 - bx, ry + (bh - 10) / 2 + (int16_t)th / 2, f);
    }
  }
}
