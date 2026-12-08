// RNG modes (T008): coin, binary coin, one die, two dice, a card, 1 in N. Every draw comes
// from the TRNG driver (D018); trng_uniform uses rejection sampling, so there is no modulo
// bias. Card draws are independent (D006). The card can flip over from its back (setting
// card_flip_anim, ui-spec 8).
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
      case ModeId::Card:
        a_ = trng_uniform(52);  // rank = a % 13, suit = a / 13
        frame_ = settings().card_flip_anim ? 0 : FLIP_FRAMES - 1;
        rendered_ = false;
        break;
      default: a_ = trng_uniform(n()) + 1; break;       // 1 in N: uniform on [1, N] (D006)
    }
    count_++;
  }
  // Card flip (ui-spec 8, setting card_flip_anim): one partial refresh per frame, so the
  // next frame starts only after the previous one has been drawn.
  bool tick(uint32_t now_ms) override {
    (void)now_ms;
    if (id_ != ModeId::Card || frame_ >= FLIP_FRAMES - 1 || !rendered_) return false;
    frame_++;
    rendered_ = false;
    return true;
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
        draw::die(c, 35, 80, 150, a_);
        draw::die(c, 215, 80, 150, b_);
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
  // Flip frames: the card turns about its horizontal axis, top edge toward the viewer
  // (Alec, 2026-12-08). Per frame: height as a fraction of full, and the widths of the top
  // and bottom edges (perspective: the nearer edge is wider). Height 0 = edge on. The edge
  // that starts at the top stays nearer and ends at the bottom, so on the face side the
  // wide edge is the bottom one.
  static constexpr uint8_t FLIP_FRAMES = 5;
  static constexpr float FLIP_H[FLIP_FRAMES] = {1.0f, 0.45f, 0.0f, 0.45f, 1.0f};
  static constexpr float FLIP_TOP[FLIP_FRAMES] = {1.0f, 1.18f, 1.0f, 0.85f, 1.0f};
  static constexpr float FLIP_BOT[FLIP_FRAMES] = {1.0f, 0.85f, 1.0f, 1.18f, 1.0f};
  static constexpr bool FLIP_FACE[FLIP_FRAMES] = {false, false, false, true, true};
  static constexpr int16_t CW = 170, CH = 236, CY = 52;

  void render_card(GFXcanvas1& c) {
    rendered_ = true;
    const int16_t cx = c.width() / 2, cy = CY + CH / 2;
    const uint8_t f = frame_ < FLIP_FRAMES ? frame_ : FLIP_FRAMES - 1;
    if (FLIP_H[f] <= 0) {  // edge on: the card's thickness
      c.fillRect(cx - CW / 2, cy - 2, CW, 4, draw::BLACK);
      return;
    }
    static GFXcanvas1 card(CW, CH);  // drawn flat at full size, then projected
    if (FLIP_FACE[f]) card_face(card); else card_back(card);
    const int16_t h = (int16_t)(CH * FLIP_H[f] + 0.5f), y0 = cy - h / 2;
    for (int16_t dy = 0; dy < h; dy++) {
      float v = (dy + 0.5f) / h;  // 0 = top row, 1 = bottom row
      int16_t sy = (int16_t)(v * CH);
      int16_t w = (int16_t)(CW * (FLIP_TOP[f] + (FLIP_BOT[f] - FLIP_TOP[f]) * v) + 0.5f);
      int16_t x0 = cx - w / 2;
      for (int16_t dx = 0; dx < w; dx++)
        if (!card.getPixel((int16_t)((int32_t)dx * CW / w), sy)) c.drawPixel(x0 + dx, y0 + dy, draw::BLACK);
    }
  }
  static void card_outline(GFXcanvas1& t) {
    t.fillScreen(draw::WHITE);
    t.fillRoundRect(0, 0, CW, CH, 12, draw::BLACK);
    t.fillRoundRect(3, 3, CW - 6, CH - 6, 10, draw::WHITE);
  }
  void card_face(GFXcanvas1& t) const {
    const uint8_t rank = a_ % 13, st = a_ / 13;
    card_outline(t);
    draw::text_at(t, RANK_SHORT[rank], 12, 36, draw::FONT_MED);  // corner indices
    draw::suit(t, 27, 60, 26, st);
    int16_t bx, by;
    uint16_t bw, bh;
    t.setFont(draw::FONT_MED);
    t.getTextBounds(RANK_SHORT[rank], 0, 0, &bx, &by, &bw, &bh);
    draw::text_at(t, RANK_SHORT[rank], CW - 12 - (int16_t)bw - bx, CH - 14, draw::FONT_MED);
    draw::suit(t, CW - 27, CH - 66, 26, st);
    draw::suit(t, CW / 2, CH / 2, 84, st);  // big pip
  }
  static void card_back(GFXcanvas1& t) {
    card_outline(t);
    // Diagonal lattice inside an inset frame.
    const int16_t m = 12, x0 = m, y0 = m, x1 = CW - m, y1 = CH - m;
    t.drawRect(x0 - 3, y0 - 3, x1 - x0 + 6, y1 - y0 + 6, draw::BLACK);
    for (int16_t d = -(y1 - y0); d < x1 - x0; d += 12) {
      for (int16_t i = 0; i < y1 - y0; i++) {
        int16_t xa = x0 + d + i, xb = x1 - (d + i) - 1;  // two diagonals
        if (xa >= x0 && xa < x1) t.drawPixel(xa, y0 + i, draw::BLACK);
        if (xb >= x0 && xb < x1) t.drawPixel(xb, y0 + i, draw::BLACK);
      }
    }
    // Blank oval in the middle with a question mark.
    t.fillRoundRect(CW / 2 - 34, CH / 2 - 26, 68, 52, 24, draw::WHITE);
    t.drawRoundRect(CW / 2 - 34, CH / 2 - 26, 68, 52, 24, draw::BLACK);
    t.drawRoundRect(CW / 2 - 33, CH / 2 - 25, 66, 50, 23, draw::BLACK);
    int16_t bx, by;
    uint16_t bw, bh;
    t.setFont(draw::FONT_MED);
    t.getTextBounds("?", 0, 0, &bx, &by, &bw, &bh);
    draw::text_at(t, "?", CW / 2 - (int16_t)bw / 2 - bx, CH / 2 + (int16_t)bh / 2, draw::FONT_MED);
  }

  ModeId id_;
  uint32_t a_ = 0, b_ = 0, count_ = 0;
  bool gear_focus_ = false, editing_ = false, rendered_ = false;
  uint8_t frame_ = 0;
  DigitEditor editor_;
};

RngMode modes[RNG_MODE_COUNT] = {RngMode(ModeId::Coin), RngMode(ModeId::BinaryCoin), RngMode(ModeId::Die),
                                 RngMode(ModeId::TwoDice), RngMode(ModeId::Card), RngMode(ModeId::OneInN)};
}  // namespace

Mode& rng_mode(ModeId id) { return modes[(uint8_t)id < RNG_MODE_COUNT ? (uint8_t)id : 0]; }
