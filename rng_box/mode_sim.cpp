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
//   0.9.44 (Alec 2026-12-18): a demo with settings (anim::has_settings: Forest fire) shows
//   the gear too, as Game of Life: the first turn selects the gear, then (D039) clockwise
//   goes down to the gear, counter-clockwise up to the info icon above it. Click on the
//   gear opens its settings page (paused): click toggles the row, Back returns and starts
//   a new run if anything changed (Forest fire: Firewall on / off).
//   0.9.45: a second row, Lightning: every 8 to 256 generations (pop-up list).
#include "anim.h"
#include "draw.h"
#include "modes.h"
#include "settings.h"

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
    if (settings_page_) return settings_event(e, turn);
    if (info_) {
      if (turn) {
        int p = info_page_ + (e == Event::TurnCW ? 1 : -1);
        if (p >= 0 && p < info_pages_) info_page_ = p;
      } else if (e == Event::Click || e == Event::Back) {
        info_ = false;
      }
      return true;  // Action does nothing here
    }
    if (turn) {
      // With a gear: the first turn selects it; then CW = gear, CCW = info (D039).
      info_focus_ = anim::has_settings(sel_) ? (icon_until_ && e == Event::TurnCCW) : true;
      icon_until_ = millis() + ICON_MS;
      if (!icon_until_) icon_until_ = 1;
      return true;
    }
    if (e == Event::Click && icon_until_) {
      icon_until_ = 0;
      if (info_focus_) { info_ = true; info_page_ = 0; }
      else {
        settings_page_ = true;
        popup_ = false;
        row_ = 0;
        firewall_before_ = settings().fire_firewall;
        loop_before_ = settings().fire_loop;
        lightning_before_ = settings().fire_lightning;
      }
      return true;
    }
    return false;  // click and Action: new start; Back: the Simulations menu
  }

  bool tick(uint32_t now) override {
    if (info_ || settings_page_) return false;  // paused under the info or settings page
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
    if (settings_page_) {
      const Settings& s = settings();
      static char rows[ROWS][40];
      snprintf(rows[R_LOOP], 40, "Induce loop fire: %s", s.fire_loop ? "true" : "false");
      snprintf(rows[R_FIREWALL], 40, "Firewall: %s", s.fire_firewall || s.fire_loop ? "on" : "off");
      if (s.fire_loop) snprintf(rows[R_LIGHTNING], 40, "Lightning: off");
      else snprintf(rows[R_LIGHTNING], 40, "Lightning: every %u gens", fire_lightning_gens(s.fire_lightning));
      const char* items[ROWS] = {rows[0], rows[1], rows[2]};
      draw::title(c, "Forest fire settings");
      draw::menu(c, items, ROWS, row_, 50);
      if (s.fire_loop)
        draw::text_centered(c, "(both set by Induce loop fire)", 170, draw::FONT_TINY);
      draw::text_centered(c, "click: change   Back: return", 296, draw::FONT_SMALL);
      if (popup_) {
        static char names[N_LIGHTNING][16];
        const char* list[N_LIGHTNING];
        for (int i = 0; i < N_LIGHTNING; i++) {
          snprintf(names[i], 16, "%u gens", fire_lightning_gens(FIRE_LIGHTNING_MIN + i));
          list[i] = names[i];
        }
        draw::popup(c, list, N_LIGHTNING, pop_sel_, s.fire_lightning - FIRE_LIGHTNING_MIN);
      }
      return;
    }
    anim::render(sel_, c);
    if (caption_until_) {
      c.fillRect(0, c.height() - 30, c.width(), 30, draw::WHITE);
      c.drawFastHLine(0, c.height() - 31, c.width(), draw::BLACK);
      draw::text_at(c, anim::caption(sel_), 6, c.height() - 8, draw::FONT_SMALL);
    }
    if (icon_until_) {
      if (anim::has_settings(sel_)) {
        draw::gear(c, !info_focus_);
        draw::info_icon(c, info_focus_, true);
      } else {
        draw::info_icon(c, true, false);
      }
    }
  }

  Refresh refresh_hint() override {
    const bool asked = anim::take_full_request();  // always taken, so a stale request cannot linger
    Refresh r = full_next_ || asked ? Refresh::Full : Refresh::NoFull;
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
    settings_page_ = false;
    icon_until_ = 0;
    hold_until_ = millis() + HOLD_START_MS;
    caption_until_ = millis() + CAPTION_MS;
    if (!caption_until_) caption_until_ = 1;
    Serial.printf("[sim] %s (start took %lu ms of TRNG)\n", anim::title(sel_), (unsigned long)(millis() - t0));
  }

  // Forest fire settings page (0.9.44, 0.9.45, 0.9.51): row 0 Induce loop fire (click toggles;
  // true shows Firewall on and Lightning off and keeps the cursor on row 0, the stored Firewall
  // and Lightning values are kept for when it is false), row 1 Firewall (click toggles), row 2
  // Lightning (click opens a pop-up of 8 to 256 generations: turn moves, click chooses,
  // Back closes). Back from the page saves; a Firewall change starts a new run (the walls
  // are laid at the start), a Lightning change applies to the run on screen.
  static constexpr uint8_t ROWS = 3, R_LOOP = 0, R_FIREWALL = 1, R_LIGHTNING = 2;
  static constexpr int N_LIGHTNING = FIRE_LIGHTNING_MAX - FIRE_LIGHTNING_MIN + 1;

  bool settings_event(Event e, bool turn) {
    Settings& s = settings();
    const int d = e == Event::TurnCW ? 1 : -1;  // D039: CW = down
    if (popup_) {
      if (turn) {
        int v = pop_sel_ + d;
        if (v >= 0 && v < N_LIGHTNING) pop_sel_ = v;
      } else if (e == Event::Click) {
        s.fire_lightning = FIRE_LIGHTNING_MIN + pop_sel_;
        popup_ = false;
      } else if (e == Event::Back) {
        popup_ = false;
      }
      return true;
    }
    if (turn) {
      int v = row_ + d;
      if (v >= 0 && v < (s.fire_loop ? 1 : ROWS)) row_ = v;  // loop: the other rows are set by it
    } else if (e == Event::Click) {
      if (row_ == R_LOOP) {
        s.fire_loop ^= 1;
      } else if (row_ == R_FIREWALL) {
        s.fire_firewall ^= 1;
      } else {
        popup_ = true;
        pop_sel_ = s.fire_lightning - FIRE_LIGHTNING_MIN;
      }
    } else if (e == Event::Back) {
      settings_page_ = false;
      const bool layout = s.fire_firewall != firewall_before_ || s.fire_loop != loop_before_;
      if (layout || s.fire_lightning != lightning_before_) settings_save();
      if (layout) start();  // walls and the loop's start are laid at the start of a run
      else full_next_ = true;
    }
    return true;  // Action does nothing on the settings page
  }

  uint8_t sel_ = 0;
  uint32_t hold_until_ = 0, caption_until_ = 0, icon_until_ = 0;
  bool full_next_ = true, info_ = false, settings_page_ = false, info_focus_ = true;
  uint8_t firewall_before_ = 0, loop_before_ = 0, row_ = 0;
  int8_t lightning_before_ = 0;
  bool popup_ = false;
  int pop_sel_ = 0;
  uint8_t info_page_ = 0, info_pages_ = 1;
};

SimMode g_sim;
}  // namespace

Mode& sim_mode() { return g_sim; }
void sim_select(uint8_t i) { g_sim.select(i); }
