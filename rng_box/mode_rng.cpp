// RNG modes (T008): coin, binary coin, one die, two dice, a card, 1 in N. Every draw comes
// from the TRNG driver (D018); trng_uniform uses rejection sampling, so there is no modulo
// bias. Card draws are independent (D006). The card flip animation setting (ui-spec 8) is
// not implemented yet.
#include <trng.h>
#include "digit_editor.h"
#include "draw.h"
#include "modes.h"

namespace {
const char* const TITLES[RNG_MODE_COUNT] = {"Coin flip", "Binary coin flip", "Roll a die",
                                            "Roll 2 dice", "Pick a card", "1 in N"};
const char* const RANK_SHORT[13] = {"2", "3", "4", "5", "6", "7", "8", "9", "10", "J", "Q", "K", "A"};
const char* const RANK_LONG[13] = {"Two", "Three", "Four", "Five", "Six", "Seven", "Eight",
                                   "Nine", "Ten", "Jack", "Queen", "King", "Ace"};
const char* const SUIT_NAME[4] = {"clubs", "diamonds", "hearts", "spades"};
constexpr uint32_t N_MAX = 999999999, N_DEFAULT = 100;

class RngMode : public Mode {
 public:
  explicit RngMode(ModeId id) : id_(id) {}
  const char* title() const override { return TITLES[(uint8_t)id_]; }
  void enter() override {
    gear_focus_ = false;
    editing_ = false;
    generate();
  }
  void generate() override {
    switch (id_) {
      case ModeId::Coin:
      case ModeId::BinaryCoin: a_ = trng_uniform(2); break;
      case ModeId::Die: a_ = trng_uniform(6) + 1; break;
      case ModeId::TwoDice: a_ = trng_uniform(6) + 1; b_ = trng_uniform(6) + 1; break;
      case ModeId::Card: a_ = trng_uniform(52); break;  // rank = a % 13, suit = a / 13
      default: a_ = trng_uniform(n()) + 1; break;       // 1 in N: uniform on [1, N] (D006)
    }
    count_++;
  }
  bool on_event(Event e) override {
    if (id_ != ModeId::OneInN) return false;
    if (editing_) {
      switch (editor_.on_event(e)) {
        case DigitEditor::Result::Editing: return true;
        case DigitEditor::Result::Cancelled: break;
        case DigitEditor::Result::Saved: {
          uint32_t v = editor_.value();
          settings().one_in_n = v < 1 ? 1 : v;
          settings_save();  // writes flash only if N changed
          generate();
          break;
        }
        case DigitEditor::Result::Reset:
          settings().one_in_n = N_DEFAULT;
          settings_save();
          generate();
          break;
      }
      editing_ = false;
      gear_focus_ = false;
      return true;
    }
    // ui-spec section 3: on the 1 in N page, turn toggles focus between result and gear.
    if (e == Event::TurnCW || e == Event::TurnCCW) { gear_focus_ = !gear_focus_; return true; }
    if (e == Event::Click && gear_focus_) {
      editor_.begin(n(), 9, true);
      editing_ = true;
      return true;
    }
    return false;  // click on the result or Generate: new draw; Back: RNG menu
  }
  void render(GFXcanvas1& c) override {
    if (editing_) {
      char hint[40], mx[16];
      draw::with_commas(mx, sizeof mx, N_MAX);
      snprintf(hint, sizeof hint, "N from 1 to %s", mx);
      editor_.render(c, "Set N", hint);
      return;
    }
    draw::title(c, title());
    char buf[40];
    switch (id_) {
      case ModeId::Coin:
      case ModeId::BinaryCoin: {
        const int16_t cx = c.width() / 2, cy = 162;
        c.fillCircle(cx, cy, 92, draw::BLACK);
        c.fillCircle(cx, cy, 86, draw::WHITE);
        c.drawCircle(cx, cy, 78, draw::BLACK);
        c.drawCircle(cx, cy, 77, draw::BLACK);
        if (id_ == ModeId::Coin) draw::text_centered(c, a_ ? "HEADS" : "TAILS", cy + 13, draw::FONT_MED);
        else draw::text_centered(c, a_ ? "1" : "0", cy + 17, draw::FONT_BIG);
        break;
      }
      case ModeId::Die:
        draw::die(c, (c.width() - 160) / 2, 80, 160, a_);
        break;
      case ModeId::TwoDice:
        draw::die(c, 50, 68, 130, a_);
        draw::die(c, 220, 68, 130, b_);
        snprintf(buf, sizeof buf, "%lu + %lu = %lu", (unsigned long)a_, (unsigned long)b_, (unsigned long)(a_ + b_));
        draw::text_centered(c, buf, 250, draw::FONT_MED);
        break;
      case ModeId::Card: render_card(c); break;
      default: {
        char num[16], mx[16];
        draw::with_commas(num, sizeof num, a_);
        draw::text_centered(c, num, 165, draw::FONT_BIG);
        draw::with_commas(mx, sizeof mx, n());
        snprintf(buf, sizeof buf, "from 1 to %s", mx);
        draw::text_centered(c, buf, 215, draw::FONT_SMALL);
        draw::gear(c, gear_focus_);
        break;
      }
    }
    snprintf(buf, sizeof buf, "draw %lu", (unsigned long)count_);  // shows a repeat is a new draw
    draw::text_at(c, buf, 12, 288, draw::FONT_SMALL);
  }

 private:
  static uint32_t n() {
    uint32_t v = settings().one_in_n;
    return v < 1 ? 1 : v > N_MAX ? N_MAX : v;
  }
  void render_card(GFXcanvas1& c) {
    const uint8_t rank = a_ % 13, st = a_ / 13;
    const int16_t x = 40, y = 54, w = 144, h = 200;
    c.fillRoundRect(x, y, w, h, 12, draw::BLACK);
    c.fillRoundRect(x + 3, y + 3, w - 6, h - 6, 10, draw::WHITE);
    // Corner indices, top-left and bottom-right.
    draw::text_at(c, RANK_SHORT[rank], x + 12, y + 34, draw::FONT_MED);
    draw::suit(c, x + 26, y + 56, 24, st);
    int16_t bx, by;
    uint16_t bw, bh;
    c.setFont(draw::FONT_MED);
    c.getTextBounds(RANK_SHORT[rank], 0, 0, &bx, &by, &bw, &bh);
    draw::text_at(c, RANK_SHORT[rank], x + w - 12 - (int16_t)bw - bx, y + h - 14, draw::FONT_MED);
    draw::suit(c, x + w - 26, y + h - 64, 24, st);
    // Big pip in the middle.
    draw::suit(c, x + w / 2, y + h / 2, 70, st);
    // Name beside the card.
    draw::text_at(c, RANK_LONG[rank], 212, 150, draw::FONT_MED);
    draw::text_at(c, "of", 212, 190, draw::FONT_SMALL);
    draw::text_at(c, SUIT_NAME[st], 212, 230, draw::FONT_MED);
  }

  ModeId id_;
  uint32_t a_ = 0, b_ = 0, count_ = 0;
  bool gear_focus_ = false, editing_ = false;
  DigitEditor editor_;
};

RngMode modes[RNG_MODE_COUNT] = {RngMode(ModeId::Coin), RngMode(ModeId::BinaryCoin), RngMode(ModeId::Die),
                                 RngMode(ModeId::TwoDice), RngMode(ModeId::Card), RngMode(ModeId::OneInN)};
}  // namespace

Mode& rng_mode(ModeId id) { return modes[(uint8_t)id < RNG_MODE_COUNT ? (uint8_t)id : 0]; }
