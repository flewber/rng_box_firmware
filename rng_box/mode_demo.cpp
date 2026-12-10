// Demos: Settings > Demos. First the Life name reveals (T025): patterns computed off the box
// (tools/life_reveal) and stored as generation 0 in demo_data.h, run by the box's own Life
// engine. Then the Life-like animations (T028, anim.cpp): random starts from the TRNG, one
// step per panel update, running until Back or the Life standby timeout; a caption names
// the animation for the first 6 s.
//   List page: turn to pick, click or Generate to play.
//   Playing: generation 0 is held for 2 s, then one generation per panel update. If the
//   demo has a reveal generation (the word appears exactly), that frame is held for 5 s,
//   then Life carries on until the board settles (period 1 or 2) or 400 generations.
//   Click or Generate replays, turning plays the next or previous demo, Back returns to
//   the list.
// Serial: at the reveal and at the end the population and settle generation are printed
// with the values the generator expected, as a check that the box runs the same rule.
#include "anim.h"
#include "demo_data.h"
#include "draw.h"
#include "life_core.h"
#include "modes.h"

namespace {
using namespace life;

constexpr uint32_t HOLD_START_MS = 2000, HOLD_REVEAL_MS = 5000;
constexpr uint32_t MAX_GEN = 400, CAPTION_MS = 6000, ANIM_HOLD_START_MS = 1000;
constexpr uint8_t TOTAL = LIFE_DEMO_COUNT + anim::COUNT;

Grid g_a, g_b, g_c;  // current, previous, the one before (period 2 check)

class DemoMode : public Mode {
 public:
  const char* title() const override { return "Demos"; }

  void enter() override {
    playing_ = false;
    full_next_ = true;
  }

  void leave() override { playing_ = false; }

  bool on_event(Event e) override {
    bool turn = e == Event::TurnCW || e == Event::TurnCCW;
    if (!playing_) {
      if (e == Event::TurnCW && sel_ + 1 < TOTAL) sel_++;
      if (e == Event::TurnCCW && sel_ > 0) sel_--;
      return turn;
    }
    if (turn) {
      sel_ = (sel_ + (e == Event::TurnCW ? 1 : TOTAL - 1)) % TOTAL;
      start();
      return true;
    }
    if (e == Event::Back) {
      playing_ = false;
      full_next_ = true;
      return true;
    }
    return false;  // Click, Generate: generate() replays
  }

  void generate() override { start(); }

  bool tick(uint32_t now) override {
    if (!playing_ || ended_) return false;
    if (now < hold_until_) return false;
    if (is_anim()) {
      bool caption_off = caption_until_ && (int32_t)(now - caption_until_) >= 0;
      if (caption_off) caption_until_ = 0;
      return anim::frame(sel_ - LIFE_DEMO_COUNT) || caption_off;
    }
    if (gen_ >= MAX_GEN) { finish(now, false); return true; }
    step(geom_, *cur_, *nxt_);
    gen_++;
    Grid* t = old_; old_ = cur_; cur_ = nxt_; nxt_ = t;  // now cur_ = gen, old_ = gen-1, nxt_ = gen-2
    if (equal(geom_, *cur_, *old_)) { mu_ = gen_ - 1; per_ = 1; finish(now, true); return true; }
    if (gen_ >= 2 && equal(geom_, *cur_, *nxt_)) { mu_ = gen_ - 2; per_ = 2; finish(now, true); return true; }
    const LifeDemo& d = LIFE_DEMOS[sel_];
    if (d.reveal && gen_ == d.reveal) {
      hold_until_ = now + HOLD_REVEAL_MS;
      uint32_t pop = population(geom_, *cur_);
      Serial.printf("[demo] %s: generation %u shows the word, %lu cells (expected %u) %s\n", d.title, d.reveal,
                    (unsigned long)pop, d.pop_reveal, pop == d.pop_reveal ? "OK" : "MISMATCH");
    }
    return true;
  }

  void render(GFXcanvas1& c) override {
    if (!playing_) {
      const char* items[TOTAL];
      for (uint8_t i = 0; i < TOTAL; i++) items[i] = i < LIFE_DEMO_COUNT ? LIFE_DEMOS[i].title : anim::title(i - LIFE_DEMO_COUNT);
      draw::title(c, "Demos");
      draw::menu(c, items, TOTAL, sel_, 52);  // scrolls
      return;
    }
    if (is_anim()) {
      anim::render(sel_ - LIFE_DEMO_COUNT, c);
      if (caption_until_) {
        c.fillRect(0, c.height() - 30, c.width(), 30, draw::WHITE);
        c.drawFastHLine(0, c.height() - 31, c.width(), draw::BLACK);
        draw::text_at(c, anim::caption(sel_ - LIFE_DEMO_COUNT), 6, c.height() - 8, draw::FONT_SMALL);
      }
      return;
    }
    const int px = geom_.px;
    for (int y = 0; y < geom_.h; y++)
      for (int x = 0; x < geom_.w; x++)
        if (cell(*cur_, x, y)) c.fillRect(geom_.ox + x * px, geom_.oy + y * px, px, px, draw::BLACK);
    if (ended_) {  // small footer, like the Life generation counter
      char b[40];
      snprintf(b, sizeof b, "gen %lu, end", (unsigned long)gen_);
      c.fillRect(0, c.height() - 30, 170, 30, draw::WHITE);
      c.drawFastHLine(0, c.height() - 31, 170, draw::BLACK);
      c.drawFastVLine(170, c.height() - 31, 31, draw::BLACK);
      draw::text_at(c, b, 6, c.height() - 8, draw::FONT_SMALL);
    }
  }

  Refresh refresh_hint() override {
    Refresh r = full_next_ ? Refresh::Full : Refresh::NoFull;
    full_next_ = false;
    return r;
  }

  uint32_t idle_timeout_ms() const override {
    if (playing_ && is_anim()) return LIFE_TIMEOUT_MIN[settings().life_timeout_idx] * 60UL * 1000UL;  // never-ending
    return playing_ && !ended_ ? UINT32_MAX : cfg::IDLE_STANDBY_MS;
  }

 private:
  bool is_anim() const { return sel_ >= LIFE_DEMO_COUNT; }

  void start() {
    if (is_anim()) {
      const uint8_t i = sel_ - LIFE_DEMO_COUNT;
      uint32_t t0 = millis();
      anim::start(i);
      playing_ = true;
      ended_ = false;
      full_next_ = true;
      hold_until_ = millis() + ANIM_HOLD_START_MS;
      caption_until_ = millis() + CAPTION_MS;
      if (!caption_until_) caption_until_ = 1;
      Serial.printf("[demo] play %s (start took %lu ms of TRNG)\n", anim::title(i), (unsigned long)(millis() - t0));
      return;
    }
    const LifeDemo& d = LIFE_DEMOS[sel_];
    geom_ = geom_for(d.px);
    cur_ = &g_a; old_ = &g_b; nxt_ = &g_c;
    clear(geom_, *cur_);
    for (int y = 0; y < geom_.h; y++)
      for (int x = 0; x < geom_.w; x++) {
        uint32_t i = (uint32_t)y * geom_.w + x;
        if (d.bits[i >> 3] >> (i & 7) & 1) cur_->r[y][x >> 5] |= 1u << (x & 31);
      }
    gen_ = 0;
    mu_ = per_ = 0;
    ended_ = false;
    playing_ = true;
    full_next_ = true;
    hold_until_ = millis() + HOLD_START_MS;
    Serial.printf("[demo] play %s: %d x %d, %lu cells\n", d.title, geom_.w, geom_.h,
                  (unsigned long)population(geom_, *cur_));
  }

  void finish(uint32_t now, bool settled) {
    (void)now;
    ended_ = true;
    const LifeDemo& d = LIFE_DEMOS[sel_];
    uint32_t pop = population(geom_, *cur_);
    if (settled)
      Serial.printf("[demo] %s: settles at %lu, period %u, %lu cells (expected %u, %u, %u) %s\n", d.title,
                    (unsigned long)mu_, per_, (unsigned long)pop, d.settle_gen, d.settle_period, d.settle_pop,
                    mu_ == d.settle_gen && per_ == d.settle_period && pop == d.settle_pop ? "OK" : "MISMATCH");
    else
      Serial.printf("[demo] %s: stopped at %u generations\n", d.title, (unsigned)MAX_GEN);
  }

  Geom geom_{};
  Grid *cur_ = &g_a, *old_ = &g_b, *nxt_ = &g_c;
  uint8_t sel_ = 0, per_ = 0;
  uint32_t gen_ = 0, mu_ = 0, hold_until_ = 0, caption_until_ = 0;
  bool playing_ = false, ended_ = false, full_next_ = true;
};

DemoMode g_mode;
}  // namespace

Mode& demo_mode() { return g_mode; }
