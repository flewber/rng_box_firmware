// Simulations (0.9.0, Alec 2026-12-14): Home > Simulations lists Game of Life and the
// Life-like animations from T028 (anim.cpp); this mode plays one of the animations.
// Each run starts from TRNG bits (D018, D019: no PRNG) and advances one step per panel
// update; a caption names it for the first 6 s.
//   Click or Action: new random start. Back: the Simulations menu. Standby after the Life
//   "Standby after" setting.
//   T032 (Alec 2026-12-17): turning no longer switches simulation (pick another from the
//   Simulations menu). A turn shows the info icon (bottom right; these have no settings,
//   so no gear) for 8 s; click on it opens the info page (the rule, how cells are made),
//   which pauses the animation. On the info page: turn = next or previous page, click or
//   Back = back to the animation.
#include "anim.h"
#include "draw.h"
#include "modes.h"

namespace {
constexpr uint32_t CAPTION_MS = 6000, HOLD_START_MS = 1000, ICON_MS = 8000;

class SimMode : public Mode {
 public:
  const char* title() const override { return anim::title(sel_); }
  void select(uint8_t i) { sel_ = i < anim::COUNT ? i : 0; }
  void enter() override { start(); }
  void generate() override { start(); }

  bool on_event(Event e) override {
    const bool turn = e == Event::TurnCW || e == Event::TurnCCW;
    if (info_) {
      if (turn) {
        int p = info_page_ + (e == Event::TurnCW ? 1 : -1);
        if (p >= 0 && p < info_pages_) info_page_ = p;
      } else if (e == Event::Click || e == Event::Back) {
        info_ = false;
      }
      return true;  // Action does nothing here
    }
    if (turn) { icon_until_ = millis() + ICON_MS; if (!icon_until_) icon_until_ = 1; return true; }
    if (e == Event::Click && icon_until_) { info_ = true; info_page_ = 0; icon_until_ = 0; return true; }
    return false;  // click and Action: new start; Back: the Simulations menu
  }

  bool tick(uint32_t now) override {
    if (info_) return false;  // paused under the info page
    bool icon_off = icon_until_ && (int32_t)(now - icon_until_) >= 0;
    if (icon_off) icon_until_ = 0;
    if ((int32_t)(now - hold_until_) < 0) return icon_off;
    bool caption_off = caption_until_ && (int32_t)(now - caption_until_) >= 0;
    if (caption_off) caption_until_ = 0;
    return anim::frame(sel_) || caption_off || icon_off;
  }

  void render(GFXcanvas1& c) override {
    if (info_) {
      info_pages_ = draw::text_page(c, anim::title(sel_), anim::info(sel_), info_page_);
      return;
    }
    anim::render(sel_, c);
    if (caption_until_) {
      c.fillRect(0, c.height() - 30, c.width(), 30, draw::WHITE);
      c.drawFastHLine(0, c.height() - 31, c.width(), draw::BLACK);
      draw::text_at(c, anim::caption(sel_), 6, c.height() - 8, draw::FONT_SMALL);
    }
    if (icon_until_) draw::info_icon(c, true, false);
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
    info_ = false;
    icon_until_ = 0;
    hold_until_ = millis() + HOLD_START_MS;
    caption_until_ = millis() + CAPTION_MS;
    if (!caption_until_) caption_until_ = 1;
    Serial.printf("[sim] %s (start took %lu ms of TRNG)\n", anim::title(sel_), (unsigned long)(millis() - t0));
  }

  uint8_t sel_ = 0;
  uint32_t hold_until_ = 0, caption_until_ = 0, icon_until_ = 0;
  bool full_next_ = true, info_ = false;
  uint8_t info_page_ = 0, info_pages_ = 1;
};

SimMode g_sim;
}  // namespace

Mode& sim_mode() { return g_sim; }
void sim_select(uint8_t i) { g_sim.select(i); }
