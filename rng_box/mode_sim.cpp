// Simulations (0.9.0, Alec 2026-12-14): Home > Simulations lists Game of Life and the
// Life-like animations from T028 (anim.cpp); this mode plays one of the animations.
// Each run starts from TRNG bits (D018, D019: no PRNG) and advances one step per panel
// update; a caption names it for the first 6 s.
//   Click or Action: new random start. Turn: next or previous simulation. Back: the
//   Simulations menu. Standby after the Life "Standby after" setting.
#include "anim.h"
#include "draw.h"
#include "modes.h"

namespace {
constexpr uint32_t CAPTION_MS = 6000, HOLD_START_MS = 1000;

class SimMode : public Mode {
 public:
  const char* title() const override { return anim::title(sel_); }
  void select(uint8_t i) { sel_ = i < anim::COUNT ? i : 0; }
  void enter() override { start(); }
  void generate() override { start(); }

  bool on_event(Event e) override {
    if (e != Event::TurnCW && e != Event::TurnCCW) return false;
    sel_ = (sel_ + (e == Event::TurnCW ? 1 : anim::COUNT - 1)) % anim::COUNT;
    start();
    return true;
  }

  bool tick(uint32_t now) override {
    if ((int32_t)(now - hold_until_) < 0) return false;
    bool caption_off = caption_until_ && (int32_t)(now - caption_until_) >= 0;
    if (caption_off) caption_until_ = 0;
    return anim::frame(sel_) || caption_off;
  }

  void render(GFXcanvas1& c) override {
    anim::render(sel_, c);
    if (caption_until_) {
      c.fillRect(0, c.height() - 30, c.width(), 30, draw::WHITE);
      c.drawFastHLine(0, c.height() - 31, c.width(), draw::BLACK);
      draw::text_at(c, anim::caption(sel_), 6, c.height() - 8, draw::FONT_SMALL);
    }
  }

  Refresh refresh_hint() override {
    Refresh r = full_next_ ? Refresh::Full : Refresh::NoFull;
    full_next_ = false;
    return r;
  }
  uint32_t idle_timeout_ms() const override { return LIFE_TIMEOUT_MIN[settings().life_timeout_idx] * 60UL * 1000UL; }
  bool full_refresh_on_leave() const override { return true; }  // D015, as Life

 private:
  void start() {
    uint32_t t0 = millis();
    anim::start(sel_);
    full_next_ = true;
    hold_until_ = millis() + HOLD_START_MS;
    caption_until_ = millis() + CAPTION_MS;
    if (!caption_until_) caption_until_ = 1;
    Serial.printf("[sim] %s (start took %lu ms of TRNG)\n", anim::title(sel_), (unsigned long)(millis() - t0));
  }

  uint8_t sel_ = 0;
  uint32_t hold_until_ = 0, caption_until_ = 0;
  bool full_next_ = true;
};

SimMode g_sim;
}  // namespace

Mode& sim_mode() { return g_sim; }
void sim_select(uint8_t i) { g_sim.select(i); }
