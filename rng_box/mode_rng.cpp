// RNG modes: STUB for T008. Draws with the TRNG driver (D018: trng_uniform uses rejection
// sampling, no modulo bias) and shows the result as plain text. T008 adds pips, card
// faces, the flip animation, the 1 in N gear and digit editor.
#include <trng.h>
#include "draw.h"
#include "modes.h"

namespace {
const char* const TITLES[RNG_MODE_COUNT] = {"Coin flip", "Binary coin flip", "Roll a die",
                                            "Roll 2 dice", "Pick a card", "1 in N"};

class RngMode : public Mode {
 public:
  explicit RngMode(ModeId id) : id_(id) {}
  const char* title() const override { return TITLES[(uint8_t)id_]; }
  void enter() override { generate(); }
  void generate() override {
    switch (id_) {
      case ModeId::Coin: snprintf(result_, sizeof result_, trng_uniform(2) ? "HEADS" : "TAILS"); break;
      case ModeId::BinaryCoin: snprintf(result_, sizeof result_, "%lu", (unsigned long)trng_uniform(2)); break;
      case ModeId::Die: snprintf(result_, sizeof result_, "%lu", (unsigned long)trng_uniform(6) + 1); break;
      case ModeId::TwoDice: {
        uint32_t a = trng_uniform(6) + 1, b = trng_uniform(6) + 1;
        snprintf(result_, sizeof result_, "%lu + %lu = %lu", (unsigned long)a, (unsigned long)b, (unsigned long)(a + b));
        break;
      }
      case ModeId::Card: {
        static const char* const RANKS[13] = {"2", "3", "4", "5", "6", "7", "8", "9", "10", "J", "Q", "K", "A"};
        static const char* const SUITS[4] = {"clubs", "diamonds", "hearts", "spades"};
        uint32_t c = trng_uniform(52);  // independent draws (D006)
        snprintf(result_, sizeof result_, "%s of %s", RANKS[c % 13], SUITS[c / 13]);
        break;
      }
      default:  // 1 in N: uniform on [1, N] (D006)
        snprintf(result_, sizeof result_, "%lu", (unsigned long)trng_uniform(settings().one_in_n) + 1);
        break;
    }
    count_++;
  }
  void render(GFXcanvas1& c) override {
    draw::title(c, title());
    draw::text_centered(c, result_, 170, draw::FONT_BIG);
    char n[24];
    snprintf(n, sizeof n, "draw %lu", (unsigned long)count_);
    draw::text_at(c, n, 12, 285, draw::FONT_SMALL);
  }

 private:
  ModeId id_;
  char result_[32] = "";
  uint32_t count_ = 0;  // makes repeated equal results visibly a new draw
};

RngMode modes[RNG_MODE_COUNT] = {RngMode(ModeId::Coin), RngMode(ModeId::BinaryCoin), RngMode(ModeId::Die),
                                 RngMode(ModeId::TwoDice), RngMode(ModeId::Card), RngMode(ModeId::OneInN)};
}  // namespace

Mode& rng_mode(ModeId id) { return modes[(uint8_t)id < RNG_MODE_COUNT ? (uint8_t)id : 0]; }
