// RNG modes (T008): coin, binary coin, one die, two dice, a card, 1 in N. Every draw comes
// from the TRNG driver (D018); trng_uniform uses rejection sampling, so there is no modulo
// bias. Card draws are independent (D006). With Settings > RNG flip animations on, the card
// flips over from its back (ui-spec 8) and the coins spin (0.9.0): one partial refresh per
// frame, from the side shown before to the new result.
#include <Fonts/FreeMonoBold12pt7b.h>
#include <math.h>
#include <trng.h>
#include <Arduino.h>
#include "digit_editor.h"
#include "draw.h"
#include <Fonts/FreeMonoBold12pt7b.h>
#include "modes.h"

void dice_roll(uint8_t out[6], uint8_t n);

namespace {
void arrow(GFXcanvas1& t, int16_t x0, int16_t y0, int16_t x1, int16_t y1) {  // 3 px shaft, filled head
  const float dx = x1 - x0, dy = y1 - y0, l = sqrtf(dx * dx + dy * dy), ux = dx / l, uy = dy / l;
  const int16_t bx = x1 - (int16_t)lroundf(ux * 12), by = y1 - (int16_t)lroundf(uy * 12);
  for (int k = -1; k <= 1; k++) t.drawLine(x0 - (int16_t)(uy * k), y0 + (int16_t)(ux * k), bx - (int16_t)(uy * k), by + (int16_t)(ux * k), draw::BLACK);
  t.fillTriangle(x1, y1, bx - (int16_t)lroundf(uy * 7), by + (int16_t)lroundf(ux * 7), bx + (int16_t)lroundf(uy * 7), by - (int16_t)lroundf(ux * 7), draw::BLACK);
}

void node(GFXcanvas1& t, int16_t x, int16_t y) {  // a list node [data | next], 84 x 36, top left x, y
  for (int k = 0; k < 3; k++) t.drawRect(x + k, y + k, 84 - 2 * k, 36 - 2 * k, draw::BLACK);
  t.fillRect(x + 50, y, 3, 36, draw::BLACK);
  t.fillRect(x + 17, y + 10, 16, 16, draw::BLACK);  // the data
  t.fillCircle(x + 67, y + 18, 4, draw::BLACK);     // the next pointer
}

// Linked list: heads = the head pointer into the first node; tails = the last node, whose
// next pointer is null (drawn as the ground symbol).
void face_list_head(GFXcanvas1& t, int16_t cx, int16_t cy) {
  draw::text_centered(t, "head", cy - 32, draw::FONT_MED);
  arrow(t, cx - 16, cy - 24, cx - 16, cy + 4);
  node(t, cx - 42, cy + 6);
  arrow(t, cx + 25, cy + 24, cx + 64, cy + 24);  // more nodes follow
}
void face_list_tail(GFXcanvas1& t, int16_t cx, int16_t cy) {
  node(t, cx - 42, cy - 52);
  arrow(t, cx + 25, cy - 34, cx + 25, cy + 6);   // next -> null
  for (int i = 0; i < 3; i++) t.fillRect(cx + 25 - 18 + 6 * i, cy + 10 + 7 * i, 36 - 12 * i, 3, draw::BLACK);
  draw::text_centered(t, "tail", cy + 58, draw::FONT_MED);
}

// Terminal, in a monospaced font with no window (Alec): heads = "$ git diff" / "HEAD"
// over two lines, left-aligned like a wrapped command with HEAD under "git"; tails =
// "$ tail -f". FreeMonoBold12pt7b advances 14 px a character.
void face_terminal(GFXcanvas1& t, int16_t cx, int16_t cy, bool heads) {
  const GFXfont* f = &FreeMonoBold12pt7b;
  if (heads) {
    const int16_t x0 = cx - 70;  // 10 characters wide
    draw::text_at(t, "$ git diff", x0, cy - 4, f);
    draw::text_at(t, "HEAD", x0 + 2 * 14, cy + 22, f);
  } else {
    draw::text_centered(t, "$ tail -f", cy + 8, f);
  }
}

const char* const COIN_STYLE_NAMES[COIN_STYLE_COUNT] = {"Linked list", "Text", "Binary", "Terminal"};
const uint8_t COIN_STYLE_MENU[COIN_STYLE_COUNT] = {COIN_TEXT, COIN_BINARY, COIN_LIST, COIN_TERMINAL};
constexpr uint32_t GEAR_MS = 8000;  // the gear hides 8 s after the last input, as in Life
}  // namespace

namespace {
const char* const TITLES[RNG_MODE_COUNT] = {"Coin flip", "Roll dice", "Pick a card", "1 in N"};
const char* const DICE_NAMES[6] = {"1 die", "2 dice", "3 dice", "4 dice", "5 dice", "6 dice"};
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
    gear_until_ = 0;
    pop_open_ = false;
    coin_page_ = false;
    if (id_ == ModeId::Coin && !restored_) {  // D061: the kept history, once after power-on
      restored_ = true;
      const Settings& s = settings();
      if (s.coin_keep) {
        hist_ = (uint64_t)s.coin_hist_hi << 32 | s.coin_hist_lo;
        hist_len_ = s.coin_hist_len;
        count_ = s.coin_count;
      }
    }
    gear_focus_ = false;
    editing_ = false;
    opt_page_ = false;
    generate();
  }
  void generate() override {
    cleanup_check_ = cleanup_now_ = cleanup_used_ = false;
    trng_fresh();  // D122: drawn now, never from bits stored earlier
    switch (id_) {
      case ModeId::Coin: {
        const uint32_t prev = a_;
        a_ = trng_uniform(2);
        coin_plan(prev);
        hist_ = hist_ << 1 | (a_ & 1);  // D061: newest flip in bit 0
        if (hist_len_ < 64) hist_len_++;
        break;
      }
      case ModeId::Dice: {
        dice_roll(dice_, dice_n());
        Serial.print("[rng] dice");  // bench log of every roll (statistics); USB serial only
        for (uint8_t i = 0; i < dice_n(); i++) Serial.printf(" %u", dice_[i]);
        Serial.println();
        break;
      }
      case ModeId::Card:
        if (settings().card_deck) {  // D084: deal from one deck until a stick click
          if (!left_) { facedown_ = true; frame_ = FLIP_FRAMES - 1; rendered_ = false; return; }  // empty: no draw
          uint32_t k = trng_uniform(left_);  // the k-th card still in the deck
          for (uint8_t i = 0; i < 52; i++)
            if (!(used_ >> i & 1) && k-- == 0) { a_ = i; break; }
          used_ |= 1ULL << a_;
          left_--;
        } else {
          a_ = trng_uniform(52);  // a fresh deck every draw: rank = a % 13, suit = a / 13
        }
        memmove(chist_ + 1, chist_, sizeof chist_ - 1);  // D086: newest first
        chist_[0] = (uint8_t)a_;
        if (chist_n_ < sizeof chist_) chist_n_++;
        facedown_ = false;
        frame_ = settings().flip_anim ? 0 : FLIP_FRAMES - 1;
        rendered_ = false;
        break;
      default: a_ = trng_uniform(n()) + 1; break;       // 1 in N: uniform on [1, N] (D006)
    }
    count_++;
  }
  // Card flip (ui-spec 8, setting flip_anim): one partial refresh per frame, so the
  // next frame starts only after the previous one has been drawn.
  // Flip frames never take the periodic full refresh (D027), the last one included: every
  // frame is a partial, and a full refresh that falls due is done afterwards as one more
  // update of the finished picture (0.9.6, Alec: an inverted last frame looks odd).
  Refresh refresh_hint() override {
    if (cleanup_now_) { cleanup_now_ = false; return Refresh::Full; }
    const bool coin = id_ == ModeId::Coin;
    const bool animated = coin ? coin_n_ > 1 : id_ == ModeId::Card && settings().flip_anim;
    if (!animated) return Refresh::Auto;
    const uint8_t last = coin ? coin_n_ - 1 : FLIP_FRAMES - 1;
    if (frame_ >= last && !cleanup_used_) cleanup_check_ = cleanup_used_ = true;  // once, after the last frame
    return Refresh::NoFull;
  }
  bool tick(uint32_t now_ms) override {
    if (gear_until_ && !pop_open_ && (int32_t)(now_ms - gear_until_) >= 0) { gear_until_ = 0; return true; }
    if (cleanup_check_ && rendered_) {
      cleanup_check_ = false;
      if (display_full_due()) { cleanup_now_ = true; return true; }
    }
    (void)now_ms;
    const bool coin = id_ == ModeId::Coin;
    const uint8_t last = coin ? coin_n_ - 1 : FLIP_FRAMES - 1;
    if (!(coin || id_ == ModeId::Card) || frame_ >= last || !rendered_) return false;
    frame_++;
    rendered_ = false;
    return true;
  }
  // D061: keep the history (if set) when leaving the page; flash is written only on change.
  void leave() override {
    if (id_ == ModeId::Card) { fresh_deck(); card_page_ = false; return; }  // D084: a visit is one deck
    if (id_ != ModeId::Coin) return;
    Settings& s = settings();
    if (s.coin_keep) {
      s.coin_hist_lo = (uint32_t)hist_;
      s.coin_hist_hi = (uint32_t)(hist_ >> 32);
      s.coin_hist_len = hist_len_;
      s.coin_count = count_;
    } else {
      s.coin_hist_lo = s.coin_hist_hi = s.coin_count = 0;
      s.coin_hist_len = 0;
      // D083: without Keep history, a session is one visit to the page: leaving it (Back to
      // the RNG menu, Home, standby) clears the history and the flip count.
      hist_ = 0;
      hist_len_ = 0;
      count_ = 0;
    }
    settings_save();
  }
  bool on_event(Event e) override {
    if (id_ == ModeId::Coin && coin_page_) return coin_page_event(e);
    if (id_ == ModeId::Card) return card_event(e);
    if (opt_page_ && !editing_) return opt_event(e);  // D106: Roll dice / 1 in N settings
    if (!editing_) return gear_event(e);  // coin, dice, 1 in N: a turn shows the gear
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
      editing_ = false;  // back to the 1 in N settings page (D106)
      return true;
    }
    return false;
  }
  void render(GFXcanvas1& c) override {
    if (editing_) {
      char hint[40], mx[16];
      draw::with_commas(mx, sizeof mx, N_MAX);
      snprintf(hint, sizeof hint, "N from 1 to %s", mx);
      editor_.render(c, "Set N", hint);
      return;
    }
    if (coin_page_) { render_coin_page(c); return; }
    if (opt_page_) { render_opt_page(c); return; }  // D106
    if (card_page_) { render_card_page(c); return; }  // D084
    draw::title(c, title());
    char buf[40];
    switch (id_) {
      case ModeId::Coin: render_coin(c); break;
      case ModeId::Dice: render_dice(c); break;
      case ModeId::Card:
        render_card_page_extras(c);
        if (settings().card_history) render_card_history(c);
        if (facedown_) render_card_back(c); else render_card(c);
        render_gear(c);
        break;
      default: {
        char num[16], mx[16];
        draw::with_commas(num, sizeof num, a_);
        draw::text_centered(c, num, 165, draw::FONT_BIG);
        draw::with_commas(mx, sizeof mx, n());
        snprintf(buf, sizeof buf, "from 1 to %s", mx);
        draw::text_centered(c, buf, 215, draw::FONT_SMALL);
        render_gear(c);  // D106: a turn shows the gear, as every RNG page
        break;
      }
    }
    if (id_ == ModeId::Coin) {
      render_coin_lines(c);
      render_gear(c);  // over the history if need be, only while it shows
      return;
    }
    if (id_ == ModeId::Dice) {
      render_gear(c);
      // D106: total (with 2+ dice) and roll count, each a setting.
      const Settings& s = settings();
      const bool tot = !s.dice_total_off && dice_n() > 1, cnt = s.dice_count_on;
      unsigned t = 0;
      for (uint8_t i = 0; i < dice_n(); i++) t += dice_[i];
      if (tot && cnt) snprintf(buf, sizeof buf, "roll %lu, total %u", (unsigned long)count_, t);
      else if (tot) snprintf(buf, sizeof buf, "total %u", t);
      else if (cnt) snprintf(buf, sizeof buf, "roll %lu", (unsigned long)count_);
      else return;
    } else
      snprintf(buf, sizeof buf, "draw %lu", (unsigned long)count_);  // shows a repeat is a new draw
    if (id_ == ModeId::Card && settings().card_count_off) return;  // D086
    if (id_ == ModeId::OneInN && !settings().oneinn_count_on) return;  // D106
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
  // Coin spin (0.9.1, Alec): seen from above, the coin spins on its edge on a table (a thin
  // edge-on bar turning), then wobbles over and lands flat with the result up. Each frame
  // is the angle of the coin's tilt axis on screen, how open it is (k: 0 = edge on,
  // 1 = flat) and, once open, which side faces up. Every flip has the same 6 frames
  // (about 3 s), so its length says nothing about the result.
  // ta: the angle the face's text sits at on screen, kept near upright (Alec, 0.9.3), apart
  // from the tilt axis, which can point anywhere.
  struct CoinFrame { float deg, k, ta; };
  static constexpr uint8_t COIN_FRAMES = 6;
  static constexpr CoinFrame COIN_SEQ[COIN_FRAMES] = {
      {0, 0.06f, 0}, {60, 0.06f, 0}, {120, 0.06f, 0}, {165, 0.3f, -20}, {205, 0.65f, -8}, {0, 1.0f, 0}};
  uint8_t coin_n_ = 1;

  void coin_plan(uint32_t prev) {
    (void)prev;
    coin_n_ = settings().coin_anim_off ? 1 : COIN_FRAMES;  // D085: Coin flip settings > Flip animation
    frame_ = 0;
    rendered_ = false;
  }

  void coin_face(GFXcanvas1& t, uint8_t side) const {
    const int16_t cx = COIN_R, cy = COIN_R;
    t.fillScreen(draw::WHITE);
    t.fillCircle(cx, cy, 92, draw::BLACK);
    t.fillCircle(cx, cy, 86, draw::WHITE);
    t.drawCircle(cx, cy, 78, draw::BLACK);
    t.drawCircle(cx, cy, 77, draw::BLACK);
    const uint8_t style = settings().coin_style;
    if (style == COIN_LIST) side ? face_list_head(t, cx, cy) : face_list_tail(t, cx, cy);
    else if (style == COIN_TERMINAL) face_terminal(t, cx, cy, side);
    else if (style == COIN_TEXT) draw::text_centered(t, side ? "HEADS" : "TAILS", cy + 13, draw::FONT_MED);
    else if (side) t.fillRect(cx - 6, cy - 45, 12, 90, draw::BLACK);  // binary 1: a vertical bar (Alec, 0.9.4)
    else { t.fillCircle(cx, cy, 42, draw::BLACK); t.fillCircle(cx, cy, 30, draw::WHITE); }  // binary 0: a ring
  }

  void render_coin(GFXcanvas1& c) {
    rendered_ = true;
    const int16_t cx = c.width() / 2, cy = coin_two_lines() ? 152 : 162;  // D061: room for two lines
    const CoinFrame& f = coin_n_ == 1 ? COIN_SEQ[COIN_FRAMES - 1] : COIN_SEQ[frame_ < coin_n_ ? frame_ : coin_n_ - 1];
    static GFXcanvas1 face(2 * COIN_R + 1, 2 * COIN_R + 1);
    coin_face(face, a_ & 1);
    const float th = f.deg * 3.14159265f / 180.0f, cs = cosf(th), sn = sinf(th);
    const float R = COIN_R, R2 = R * R;
    const float dl = (f.deg - f.ta) * 3.14159265f / 180.0f, dc = cosf(dl), ds = sinf(dl);  // face turn
    if (f.k < 0.1f) {  // edge on: a hollow bar, the coin's thickness, with its reeded grooves
      coin_edge(c, cx, cy, cs, sn);
      return;
    }
    // Tilted: the edge shows below the face, offset along the short axis (most when edge
    // on, none when flat): outlined, with grooves running across it.
    const float rim = COIN_T * sqrtf(1.0f - f.k * f.k), ox = -sn * rim, oy = cs * rim;
    const int16_t pad = COIN_T + 2;
    for (int16_t y = -COIN_R - pad; y <= COIN_R + pad; y++)
      for (int16_t x = -COIN_R - pad; x <= COIN_R + pad; x++) {
        // Face: rotate into the coin's frame, stretch the short axis back to a circle.
        float u = x * cs + y * sn, v = (-x * sn + y * cs) / f.k;
        if (u * u + v * v <= R2) {
          float fu = u * dc - v * ds, fv = u * ds + v * dc;  // turn the face so its text sits at ta
          if (!face.getPixel((int16_t)lroundf(R + fu), (int16_t)lroundf(R + fv))) c.drawPixel(cx + x, cy + y, draw::BLACK);
          continue;
        }
        float xr = x - ox, yr = y - oy;
        float ur = xr * cs + yr * sn, vr = (-xr * sn + yr * cs) / f.k;
        float d2 = ur * ur + vr * vr;
        if (d2 > R2) continue;
        // Outer outline: within 2 px of the shifted ellipse's edge (step 2 px further out
        // along the offset and see if that point is outside).
        float xo = xr - 2 * sn, yo = yr + 2 * cs;
        float uo = xo * cs + yo * sn, vo = (-xo * sn + yo * cs) / f.k;
        bool outline = uo * uo + vo * vo > R2;
        // Grooves: the offset is along the short axis only, so a groove keeps its
        // long-axis position u = R cos(angle), as in the edge-on view.
        bool groove = is_groove(ur);
        if (outline || groove) c.drawPixel(cx + x, cy + y, draw::BLACK);
      }
  }

  // Edge-on coin: a rotated rectangle (diameter x thickness), outlined 2 px, with the
  // reeding as lines across the thickness. Grooves are evenly spaced around the rim, so
  // seen side on they bunch up towards the two ends (position = R sin of their angle).
  static void coin_edge(GFXcanvas1& c, int16_t cx, int16_t cy, float cs, float sn) {
    const float hl = COIN_R, ht = COIN_T / 2.0f;
    auto P = [&](float u, float v, int16_t& X, int16_t& Y) {  // coin frame to screen
      X = (int16_t)lroundf(cx + u * cs - v * sn);
      Y = (int16_t)lroundf(cy + u * sn + v * cs);
    };
    auto line = [&](float u0, float v0, float u1, float v1) {
      int16_t x0, y0, x1, y1;
      P(u0, v0, x0, y0);
      P(u1, v1, x1, y1);
      c.drawLine(x0, y0, x1, y1, draw::BLACK);
    };
    for (float k = 0; k < 2.0f; k += 0.5f) {  // outline, 2 px (steps of half a pixel)
      line(-hl + k, -ht + k, hl - k, -ht + k);
      line(-hl + k, ht - k, hl - k, ht - k);
      line(-hl + k, -ht + k, -hl + k, ht - k);
      line(hl - k, -ht + k, hl - k, ht - k);
    }
    for (int i = 1; i < GROOVES; i++) {  // grooves across the visible half of the rim
      float u = hl * cosf(i * 3.14159265f / GROOVES);
      if (fabsf(u) > hl - 3) continue;  // too close to the ends to draw apart
      line(u, -ht + 2, u, ht - 2);
    }
  }
  static constexpr int GROOVES = 40;  // per half turn of the rim
  static bool is_groove(float u) {    // u: long-axis position, -COIN_R..COIN_R
    if (fabsf(u) > COIN_R - 3) return false;
    float a = acosf(u / COIN_R) * GROOVES / 3.14159265f;  // groove index, fractional
    float uc = COIN_R * cosf(lroundf(a) * 3.14159265f / GROOVES);
    return fabsf(u - uc) < 0.7f;
  }
  static constexpr int16_t COIN_T = 16;  // thickness in px (thicker than real, to show the grooves)
  static constexpr int16_t COIN_R = 92;

  static uint8_t dice_n() { uint8_t n = settings().dice_count; return n >= 1 && n <= 6 ? n : 2; }
  // 1 or 2 dice large in a row; 3 in a row; 4 to 6 in two rows (top row first), kept clear
  // of the gear in the bottom right corner.
  void render_dice(GFXcanvas1& c) const {
    const uint8_t n = dice_n();
    const int16_t W = c.width();
    if (n == 1) { draw::die(c, (W - 160) / 2, 80, 160, dice_[0]); return; }
    if (n == 2) { draw::die(c, 35, 80, 150, dice_[0]); draw::die(c, 215, 80, 150, dice_[1]); return; }
    if (n == 3) { for (int i = 0; i < 3; i++) draw::die(c, 15 + i * 130, 100, 110, dice_[i]); return; }
    const int16_t s = 94, g = 18;
    const uint8_t top = n == 4 ? 2 : 3, bottom = n - top;
    for (uint8_t i = 0; i < n; i++) {
      const bool row2 = i >= top;
      const uint8_t k = row2 ? bottom : top, j = row2 ? i - top : i;
      const int16_t x0 = (W - (k * s + (k - 1) * g)) / 2;
      draw::die(c, x0 + j * (s + g), row2 ? 154 : 54, s, dice_[i]);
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
  uint32_t a_ = 0, count_ = 0;
  uint8_t dice_[6] = {};
  bool gear_focus_ = false, editing_ = false, rendered_ = false;
  bool cleanup_used_ = false, pop_open_ = false;
  uint32_t gear_until_ = 0;
  uint8_t pop_sel_ = 0;

  // Coin flip and Roll dice pages: turning shows the gear; click on it opens a pop-up list
  // (coin: Text, Binary, Linked list, Terminal; dice: 1 to 6 dice). Without the gear,
  // click and Action draw again.
  uint8_t pop_count() const { return id_ == ModeId::Coin ? COIN_STYLE_COUNT : 6; }
  uint8_t pop_current() const {
    if (id_ == ModeId::Dice) return dice_n() - 1;
    for (uint8_t i = 0; i < COIN_STYLE_COUNT; i++) if (COIN_STYLE_MENU[i] == settings().coin_style) return i;
    return 0;
  }
  void pop_choose(uint8_t i) {
    if (id_ == ModeId::Dice) settings().dice_count = i + 1; else settings().coin_style = COIN_STYLE_MENU[i];
    settings_save();  // writes flash only if it changed
    generate();  // a new flip in the new style, or a new roll with the new number of dice
  }
  void render_gear(GFXcanvas1& c) {
    if (gear_until_ || pop_open_) draw::gear(c, true);
    if (!pop_open_) return;
    const char* items[6];
    for (uint8_t i = 0; i < pop_count(); i++)
      items[i] = id_ == ModeId::Coin ? COIN_STYLE_NAMES[COIN_STYLE_MENU[i]] : DICE_NAMES[i];
    draw::popup(c, items, pop_count(), pop_sel_, pop_current());
  }
  bool gear_event(Event e) {
    const bool turn = e == Event::TurnCW || e == Event::TurnCCW;
    if (pop_open_) {
      if (e == Event::TurnCW && pop_sel_ + 1 < pop_count()) pop_sel_++;
      else if (e == Event::TurnCCW && pop_sel_ > 0) pop_sel_--;
      else if (e == Event::Click) {
        pop_open_ = false;
        gear_until_ = 0;
        pop_choose(pop_sel_);
      } else if (e == Event::Back) { pop_open_ = false; gear_until_ = millis() + GEAR_MS; }
      else if (e != Event::Action) return false;  // Hold, ActionHold: as usual
      return true;
    }
    if (turn) { gear_until_ = millis() + GEAR_MS; if (!gear_until_) gear_until_ = 1; return true; }
    if (e == Event::Click && gear_until_) {
      if (id_ == ModeId::Dice || id_ == ModeId::OneInN) {  // D106: a settings page
        opt_page_ = true;
        opt_row_ = 0;
        gear_until_ = 0;
        return true;
      }
      if (id_ == ModeId::Coin) {  // D061: its own settings page
        coin_page_ = true;
        coin_row_ = 0;
        gear_until_ = 0;
        frame_ = coin_n_ ? coin_n_ - 1 : 0;  // no flip frames under the page
        return true;
      }
      pop_open_ = true;
      pop_sel_ = pop_current();
      return true;
    }
    return false;  // click without the gear, or Action: flip; Back: the menu
  }
  // ---- D106: Roll dice and 1 in N settings pages ----
  // Roll dice: Dice (pop-up 1 to 6), Show total, Show roll count.
  // 1 in N: N (the digit editor), Show draw count.
  bool opt_page_ = false;
  uint8_t opt_row_ = 0;
  uint8_t opt_rows() const { return id_ == ModeId::Dice ? 3 : 2; }
  bool opt_event(Event e) {
    Settings& s = settings();
    if (pop_open_) {  // the dice count pop-up
      if (e == Event::TurnCW && pop_sel_ + 1 < 6) pop_sel_++;
      else if (e == Event::TurnCCW && pop_sel_ > 0) pop_sel_--;
      else if (e == Event::Click) { s.dice_count = pop_sel_ + 1; pop_open_ = false; generate(); }
      else if (e == Event::Back) pop_open_ = false;
      else if (e != Event::Action) return false;
      return true;
    }
    if (e == Event::TurnCW && opt_row_ + 1 < opt_rows()) opt_row_++;
    else if (e == Event::TurnCCW && opt_row_ > 0) opt_row_--;
    else if (e == Event::Click) {
      if (id_ == ModeId::Dice) {
        if (opt_row_ == 0) { pop_open_ = true; pop_sel_ = dice_n() - 1; }
        else if (opt_row_ == 1) s.dice_total_off ^= 1;
        else s.dice_count_on ^= 1;
      } else {
        if (opt_row_ == 0) { editor_.begin(n(), 9, true); editing_ = true; }
        else s.oneinn_count_on ^= 1;
      }
    } else if (e == Event::Back) { opt_page_ = false; settings_save(); }
    else if (e != Event::Action) return false;  // Hold, ActionHold: as usual
    return true;
  }
  void render_opt_page(GFXcanvas1& c) {
    const Settings& s = settings();
    static char rows[3][40];
    const char* items[3];
    if (id_ == ModeId::Dice) {
      snprintf(rows[0], 40, "Dice: %u", dice_n());
      snprintf(rows[1], 40, "Show total: %s", s.dice_total_off ? "false" : "true");
      snprintf(rows[2], 40, "Show roll count: %s", s.dice_count_on ? "true" : "false");
    } else {
      char v[16];
      draw::with_commas(v, sizeof v, n());
      snprintf(rows[0], 40, "N: %s", v);
      snprintf(rows[1], 40, "Show draw count: %s", s.oneinn_count_on ? "true" : "false");
    }
    for (uint8_t i = 0; i < 3; i++) items[i] = rows[i];
    draw::menu_page(c, id_ == ModeId::Dice ? "Roll dice settings" : "1 in N settings", items, opt_rows(), opt_row_);
    if (pop_open_) {
      const char* names[6];
      for (uint8_t i = 0; i < 6; i++) names[i] = DICE_NAMES[i];
      draw::popup(c, names, 6, pop_sel_, dice_n() - 1);
    }
  }

  // ---- Coin flip (D061): settings page, flip count and history lines ----
  static constexpr uint8_t CR_FACE = 0, CR_ANIM = 1, CR_COUNT = 2, CR_HIST = 3, CR_KEEP = 4, CR_ROWS = 5;
  static constexpr int16_t COUNT_MAX_W = 130;  // left of the coin even when it is raised
  bool coin_two_lines() const { return !settings().coin_count_off && settings().coin_history; }
  void render_coin_lines(GFXcanvas1& c) const {
    const Settings& s = settings();
    const int16_t H = c.height();
    if (s.coin_history && hist_len_) {
      // D082: monospaced, newest on the left, older ones shift right and stop before the
      // edge (the gear may cover the end). The newest shows '?' until its flip animation
      // has landed. Binary face: 1 / 0; every other face: H / T.
      c.setFont(&FreeMonoBold12pt7b);
      const int16_t adv = 14, fit = (c.width() - 24) / adv;
      const int n = hist_len_ < fit ? hist_len_ : fit;
      const bool bin = s.coin_style == COIN_BINARY;
      const bool landing = coin_n_ > 1 && frame_ < coin_n_ - 1;
      char h[40];
      for (int i = 0; i < n; i++) {
        const bool heads = (hist_ >> i) & 1;
        h[i] = i == 0 && landing ? '?' : bin ? (heads ? '1' : '0') : (heads ? 'H' : 'T');
      }
      h[n] = 0;
      draw::text_at(c, h, 12, H - 10, &FreeMonoBold12pt7b);
    }
    if (s.coin_count_off) return;
    char n[16], buf[24];
    draw::with_commas(n, sizeof n, count_);
    snprintf(buf, sizeof buf, "flip %s", n);
    const int16_t y = s.coin_history ? H - 36 : H - 12;
    int16_t bx, by;
    uint16_t bw, bh;
    c.setFont(draw::FONT_SMALL);
    c.getTextBounds(buf, 0, 0, &bx, &by, &bw, &bh);
    const GFXfont* f = draw::FONT_SMALL;
    if (bx + (int16_t)bw > COUNT_MAX_W) {
      f = draw::FONT_TINY;
      c.setFont(f);
      c.getTextBounds(buf, 0, 0, &bx, &by, &bw, &bh);
      if (bx + (int16_t)bw > COUNT_MAX_W) snprintf(buf, sizeof buf, "flip 9,999,999+");
    }
    draw::text_at(c, buf, 12, y, f);
  }
  void render_coin_page(GFXcanvas1& c) {
    const Settings& s = settings();
    static char rows[CR_ROWS][44];
    snprintf(rows[CR_FACE], 44, "Coin face: %s", COIN_STYLE_NAMES[s.coin_style]);
    snprintf(rows[CR_ANIM], 44, "Flip animation: %s", s.coin_anim_off ? "false" : "true");
    snprintf(rows[CR_COUNT], 44, "Show flip count: %s", s.coin_count_off ? "false" : "true");
    snprintf(rows[CR_HIST], 44, "Show flip history: %s", s.coin_history ? "true" : "false");
    snprintf(rows[CR_KEEP], 44, "Keep history between sessions: %s", s.coin_keep ? "true" : "false");
    const char* items[CR_ROWS] = {rows[0], rows[1], rows[2], rows[3], rows[4]};
    draw::menu_page(c, "Coin flip settings", items, CR_ROWS, coin_row_);
    if (pop_open_) {
      const char* names[COIN_STYLE_COUNT];
      for (uint8_t i = 0; i < COIN_STYLE_COUNT; i++) names[i] = COIN_STYLE_NAMES[COIN_STYLE_MENU[i]];
      draw::popup(c, names, COIN_STYLE_COUNT, pop_sel_, pop_current());
    }
  }
  // Turn: row; click: toggle (Coin face: pop-up); Back: the coin page, a new flip only if
  // the face changed. Action does nothing here.
  bool coin_page_event(Event e) {
    Settings& s = settings();
    if (pop_open_) {
      if (e == Event::TurnCW && pop_sel_ + 1 < COIN_STYLE_COUNT) pop_sel_++;
      else if (e == Event::TurnCCW && pop_sel_ > 0) pop_sel_--;
      else if (e == Event::Click) { s.coin_style = COIN_STYLE_MENU[pop_sel_]; pop_open_ = false; }
      else if (e == Event::Back) pop_open_ = false;
      else if (e != Event::Action) return false;
      return true;
    }
    if (e == Event::TurnCW && coin_row_ + 1 < CR_ROWS) coin_row_++;
    else if (e == Event::TurnCCW && coin_row_ > 0) coin_row_--;
    else if (e == Event::Click) {
      if (coin_row_ == CR_FACE) { pop_open_ = true; pop_sel_ = pop_current(); }
      else if (coin_row_ == CR_ANIM) s.coin_anim_off ^= 1;
      else if (coin_row_ == CR_COUNT) s.coin_count_off ^= 1;
      else if (coin_row_ == CR_HIST) s.coin_history ^= 1;
      else s.coin_keep ^= 1;
    } else if (e == Event::Back) {
      coin_page_ = false;
      settings_save();  // only if something changed
      rendered_ = true;
      frame_ = coin_n_ ? coin_n_ - 1 : 0;  // back to the result as it was, no new flip
    } else if (e != Event::Action) return false;  // Hold, ActionHold: as usual
    return true;
  }
  bool coin_page_ = false, restored_ = false;
 public:
  // D100: Enter locked mode and Restore all defaults clear every coin and card history
  // (RAM and the kept copy in settings).
  void clear_history() {
    hist_ = 0; hist_len_ = 0; count_ = 0; restored_ = true;
    used_ = 0; left_ = 52; chist_n_ = 0;
    Settings& s = settings();
    s.coin_hist_lo = s.coin_hist_hi = s.coin_count = 0;
    s.coin_hist_len = 0;
  }
 private:
  uint8_t coin_row_ = 0, hist_len_ = 0;
  uint64_t hist_ = 0;

  // ---- Pick a card (D084, D090): Fresh deck every draw, or on a stick hold ----
  // D090: in deck mode the card page uses the stick hold itself (not Home).
  bool takes_hold() const override { return id_ == ModeId::Card && settings().card_deck && !card_page_; }
  bool card_page_ = false, facedown_ = false;
  uint64_t used_ = 0;  // cards dealt from the current deck (bit = rank + 13 * suit)
  uint8_t left_ = 52;
  void fresh_deck() { used_ = 0; left_ = 52; chist_n_ = 0; }  // D086: the history goes with the deck
  uint8_t chist_[6] = {}, chist_n_ = 0;  // D086, D089: the last 6 cards this visit, newest first
  bool card_event(Event e) {
    Settings& s = settings();
    if (card_page_) {  // settings page: turn picks the row, click toggles, Back returns
      if (e == Event::TurnCW && card_row_ + 1 < CARD_ROWS) card_row_++;
      else if (e == Event::TurnCCW && card_row_ > 0) card_row_--;
      else if (e == Event::Click && card_row_ == 0) { s.card_deck ^= 1; fresh_deck(); facedown_ = s.card_deck; frame_ = FLIP_FRAMES - 1; }
      else if (e == Event::Click && card_row_ == 1) s.flip_anim ^= 1;
      else if (e == Event::Click && card_row_ == 2) s.card_count_off ^= 1;
      else if (e == Event::Click) s.card_history ^= 1;
      else if (e == Event::Back) { card_page_ = false; settings_save(); }
      else if (e != Event::Action) return false;
      return true;
    }
    if (e == Event::TurnCW || e == Event::TurnCCW) { gear_until_ = millis() + GEAR_MS; if (!gear_until_) gear_until_ = 1; return true; }
    if (e == Event::Click && gear_until_) { card_page_ = true; card_row_ = 0; gear_until_ = 0; frame_ = FLIP_FRAMES - 1; return true; }
    if (e == Event::Hold && s.card_deck) {  // D090: a stick hold is a fresh deck, face down until a draw
      fresh_deck();
      facedown_ = true;
      frame_ = FLIP_FRAMES - 1;  // no flip frames under the face-down card
      rendered_ = false;
      return true;
    }
    return false;  // Action and Click: draw (D090: Click draws in deck mode too); Back: the menu
  }
  uint8_t card_row_ = 0;  // 0 Fresh deck, 1 Flip animation (D085), 2 draw count, 3 history (D086)
  static constexpr uint8_t CARD_ROWS = 4;
  void render_card_page(GFXcanvas1& c) {
    const Settings& s = settings();
    static char rows[CARD_ROWS][40];
    snprintf(rows[0], 40, "Fresh deck: %s", s.card_deck ? "on stick hold" : "every draw");
    snprintf(rows[1], 40, "Flip animation: %s", s.flip_anim ? "true" : "false");
    snprintf(rows[2], 40, "Show draw count: %s", s.card_count_off ? "false" : "true");
    snprintf(rows[3], 40, "Show card history: %s", s.card_history ? "true" : "false");
    const char* items[CARD_ROWS] = {rows[0], rows[1], rows[2], rows[3]};
    draw::menu_page(c, "Pick a card settings", items, CARD_ROWS, card_row_);
  }
  // D086, D089: the history in one column left of the card, 6 rows, newest at the top,
  // older ones shift down and drop off: rank, then a small suit (red hollow).
  // The newest shows "??" while its flip animation runs; older ones shift down.
  void render_card_history(GFXcanvas1& c) const {
    const bool landing = settings().flip_anim && frame_ < FLIP_FRAMES - 1;
    for (uint8_t i = 0; i < chist_n_; i++) {
      const int16_t x = 14, y = 78 + i * 30;  // D089: the left column only
      if (i == 0 && landing) {  // "??": rank and suit not known until the card lands
        draw::text_at(c, "?", x, y, draw::FONT_SMALL);
        draw::text_at(c, "?", x + 44, y, draw::FONT_SMALL);
        continue;
      }
      draw::text_at(c, RANK_SHORT[chist_[i] % 13], x, y, draw::FONT_SMALL);
      draw::suit(c, x + 50, y - 8, 16, chist_[i] / 13);
    }
  }
  // Deck mode: cards left (above the draw count) and the click hint, beside the card.
  void render_card_page_extras(GFXcanvas1& c) const {
    if (!settings().card_deck) return;
    char b[24];
    if (left_) snprintf(b, sizeof b, "%u left", left_); else snprintf(b, sizeof b, "empty");
    draw::text_at(c, b, 12, 264, draw::FONT_SMALL);
    const int16_t rx = 343;  // right of the card (x 285 to 400)
    auto mid = [&](const char* t, int16_t y) {
      int16_t bx, by;
      uint16_t bw, bh;
      c.setFont(draw::FONT_TINY);
      c.getTextBounds(t, 0, 0, &bx, &by, &bw, &bh);
      draw::text_at(c, t, rx - (int16_t)bw / 2 - bx, y, draw::FONT_TINY);
    };
    // D091: bottom right, clear of the flip animation (whose near edge swings wider than
    // the card at mid-height); the gear covers it while the gear shows.
    mid("Hold click for", 266);
    mid("fresh deck", 286);
  }
  void render_card_back(GFXcanvas1& c) {
    rendered_ = true;
    static GFXcanvas1 back(CW, CH);
    card_back(back);
    const int16_t x0 = c.width() / 2 - CW / 2;
    for (int16_t y = 0; y < CH; y++)
      for (int16_t x = 0; x < CW; x++)
        if (!back.getPixel(x, y)) c.drawPixel(x0 + x, CY + y, draw::BLACK);
  }

  bool cleanup_check_ = false, cleanup_now_ = false;
  uint8_t frame_ = 0;
  DigitEditor editor_;
};

}  // namespace

// One roll of n dice (1..6 each, 0 for the unused slots up to 6), as on the Roll dice page.
void dice_roll(uint8_t out[6], uint8_t n) {
  for (uint8_t i = 0; i < 6; i++) out[i] = i < n ? trng_uniform(6) + 1 : 0;
}

// Bench statistics (serial "D"): `rolls` rolls of the current number of dice, through
// dice_roll(), printed as digits, 50 rolls a line: "DICE <dice> <rolls>", lines, "END".
void dice_dump(Print& out, uint32_t rolls) {
  uint8_t n = settings().dice_count;
  if (n < 1 || n > 6) n = 2;
  out.printf("DICE %u %lu\n", n, (unsigned long)rolls);
  char line[6 * 50 + 1];
  uint32_t done = 0;
  while (done < rolls) {
    int k = 0;
    for (int r = 0; r < 50 && done < rolls; r++, done++) {
      uint8_t d[6];
      dice_roll(d, n);
      for (uint8_t i = 0; i < n; i++) line[k++] = '0' + d[i];
    }
    line[k] = 0;
    out.println(line);
  }
  out.println("END");
}

namespace {
RngMode modes[RNG_MODE_COUNT] = {RngMode(ModeId::Coin), RngMode(ModeId::Dice), RngMode(ModeId::Card),
                                 RngMode(ModeId::OneInN)};
}  // namespace

Mode& rng_mode(ModeId id) { return modes[(uint8_t)id < RNG_MODE_COUNT ? (uint8_t)id : 0]; }
void rng_clear_histories() { for (auto& m : modes) m.clear_history(); }
