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
        snap_ = snapshot();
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
    if (settings_page_) { render_settings(c); return; }
    anim::render(sel_, c);
    // T042: the name and one metadata item, for the first 6 s and while the icons show
    // (the rule itself is on the info page).
    if (caption_until_ || icon_until_) {
      char m[24];
      anim::meta(sel_, m, sizeof m);
      draw::sim_strip(c, anim::title(sel_), m, icon_until_ ? 58 : 0);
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
  // D066: each simulation's own Standby after (Life's setting until 0.9.70).
  uint32_t idle_timeout_ms() const override {
    return LIFE_TIMEOUT_MIN[sim_timeout_idx(tcode())] * 60UL * 1000UL;
  }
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

  // Settings page (D066, Alec 2026-12-24: every simulation has its own, nothing shared).
  // Rows by simulation:
  //   Day and Night, Seeds, Maze rule: Cell size, Loop borders, Random flips, Standby after
  //   Crystal growth, Generate maze and solve: Standby after
  //   Forest fire: Induce loop fire, Firewall, Lightning, Standby after (0.9.44 to 0.9.51;
  //   Induce loop fire true sets Firewall and Lightning, so the cursor skips them)
  // Click toggles a true/false row or opens a pop-up (turn, click to choose, Back to close).
  // Back from the page saves; a change to the grid (cell size, borders, firewall, loop fire)
  // starts a new run, the rest apply to the run on screen.
  enum Row : uint8_t { R_SIZE, R_WRAP, R_FLIPS, R_LOOP, R_FIREWALL, R_LIGHTNING, R_SPEED, R_LEN, R_MULT, R_CANDLE, R_MA, R_TIMEOUT };
  static constexpr uint8_t SIZES[4] = {2, 4, 8, 16};
  static constexpr const char* const* FLIP_NAMES = LIFE_FLIP_NAMES;  // D098
  bool rule() const { return sel_ < 3; }
  // Standby after code of this simulation (D066; Merry Christmas has its own byte, D071).
  uint8_t& tcode() const {
    Settings& s = settings();
    return sel_ < 6 ? s.sim_timeout[sel_] : sel_ == 7 ? s.sim_timeout_ticker : s.sim_timeout_xmas;
  }
  uint8_t rows(Row* out) const {
    uint8_t n = 0;
    if (rule()) { out[n++] = R_SIZE; out[n++] = R_WRAP; out[n++] = R_FLIPS; }
    if (sel_ == 4) out[n++] = R_SIZE;  // D099: the maze's cell size
    if (sel_ == 5) { out[n++] = R_LOOP; out[n++] = R_FIREWALL; out[n++] = R_LIGHTNING; }
    if (sel_ == 7) { out[n++] = R_SPEED; out[n++] = R_LEN; out[n++] = R_MULT; out[n++] = R_CANDLE; out[n++] = R_MA; }  // D074 Stock ticker
    out[n++] = R_TIMEOUT;
    return n;
  }
  bool row_off(Row r) const { return settings().fire_loop && (r == R_FIREWALL || r == R_LIGHTNING); }
  uint8_t cell_px() const {
    if (sel_ == 4) { const uint8_t v = settings().maze_px; return v ? v : 4; }  // D099
    const uint8_t v = settings().sim_cell_px[sel_];
    return v ? v : (sel_ == 0 ? 4 : 2);
  }
  // What a change must restart: the grid's shape and the fire's walls.
  uint32_t snapshot() const {
    const Settings& s = settings();
    return sel_ == 4 ? (uint32_t)cell_px() << 8
         : rule() ? (uint32_t)cell_px() << 8 | s.sim_dead_edges[sel_]
                  : (uint32_t)s.fire_firewall << 1 | s.fire_loop;
  }
  static void speed_text(char* out, size_t n, uint8_t i) {  // D074: time between generations
    const uint32_t ms = TICKER_STEP_MS[i < TICKER_SPEED_COUNT ? i : 0];
    if (!ms) snprintf(out, n, "every update");
    else if (ms < 60000) snprintf(out, n, "1 per %lu s", (unsigned long)(ms / 1000));
    else snprintf(out, n, "1 per min");
  }
  static void candle_text(char* out, size_t n, uint8_t i) {
    if (!TICKER_CANDLE[i]) snprintf(out, n, "off"); else snprintf(out, n, "%u gens", TICKER_CANDLE[i]);
  }
  static void ma_text(char* out, size_t n, uint8_t i) {
    if (!TICKER_MA[i]) snprintf(out, n, "off"); else snprintf(out, n, "%u gens", TICKER_MA[i]);
  }
  static void timeout_text(char* out, size_t n, uint16_t t) {
    if (t >= 60) snprintf(out, n, "%u h", t / 60); else snprintf(out, n, "%u min", t);
  }
  int pop_count(Row r) const {
    return r == R_SIZE ? 4 : r == R_FLIPS ? LIFE_FLIP_COUNT : r == R_LIGHTNING ? N_LIGHTNING : r == R_SPEED ? TICKER_SPEED_COUNT
           : r == R_LEN ? TICKER_LEN_COUNT : r == R_MULT ? TICKER_MULT_COUNT : r == R_CANDLE ? TICKER_CANDLE_COUNT : r == R_MA ? TICKER_MA_COUNT : LIFE_TIMEOUT_COUNT;
  }
  int pop_value(Row r) const {
    const Settings& s = settings();
    switch (r) {
      case R_SIZE: for (int i = 0; i < 4; i++) if (SIZES[i] == cell_px()) return i; return 1;
      case R_FLIPS: return s.sim_flip_idx[sel_];
      case R_LIGHTNING: return s.fire_lightning - FIRE_LIGHTNING_MIN;
      case R_SPEED: return s.ticker_speed;
      case R_LEN: return ticker_len_idx(s.ticker_len);
      case R_MULT: return s.ticker_mult;
      case R_CANDLE: return s.ticker_candles;
      case R_MA: return s.ticker_ma;
      default: return sim_timeout_idx(tcode());
    }
  }
  void pop_set(Row r, int i) {
    Settings& s = settings();
    switch (r) {
      case R_SIZE: if (sel_ == 4) s.maze_px = SIZES[i]; else s.sim_cell_px[sel_] = SIZES[i]; break;
      case R_FLIPS: s.sim_flip_idx[sel_] = i; break;
      case R_LIGHTNING: s.fire_lightning = FIRE_LIGHTNING_MIN + i; break;
      case R_SPEED: s.ticker_speed = i; break;
      case R_LEN: s.ticker_len = ticker_len_code(i); break;
      case R_MULT: s.ticker_mult = i; break;
      case R_CANDLE: s.ticker_candles = i; break;
      case R_MA: s.ticker_ma = i; break;
      default: tcode() = sim_timeout_code(i); break;
    }
  }

  void render_settings(GFXcanvas1& c) {
    const Settings& s = settings();
    Row r[7];
    const uint8_t n = rows(r);
    static char lines[7][44];
    const char* items[7];
    char tv[16];
    for (uint8_t i = 0; i < n; i++) {
      switch (r[i]) {
        case R_SIZE: snprintf(lines[i], 44, "Cell size: %u px", cell_px()); break;
        case R_WRAP: snprintf(lines[i], 44, "Loop borders: %s", s.sim_dead_edges[sel_] ? "false" : "true"); break;
        case R_FLIPS: snprintf(lines[i], 44, "Random flips: %s", FLIP_NAMES[s.sim_flip_idx[sel_]]); break;
        case R_LOOP: snprintf(lines[i], 44, "Induce loop fire: %s", s.fire_loop ? "true" : "false"); break;
        case R_FIREWALL: snprintf(lines[i], 44, "Firewall: %s", s.fire_firewall || s.fire_loop ? "true" : "false"); break;
        case R_LIGHTNING:
          if (s.fire_loop) snprintf(lines[i], 44, "Lightning: off");
          else snprintf(lines[i], 44, "Lightning: every %u gens", fire_lightning_gens(s.fire_lightning));
          break;
        case R_SPEED: speed_text(tv, sizeof tv, s.ticker_speed); snprintf(lines[i], 44, "Speed: %s", tv); break;
        case R_LEN: snprintf(lines[i], 44, "History length: %u gens", TICKER_LEN[ticker_len_idx(s.ticker_len)]); break;
        case R_MULT: snprintf(lines[i], 44, "Multiplier: %s", TICKER_MULT_NAMES[s.ticker_mult]); break;
        case R_CANDLE: candle_text(tv, sizeof tv, s.ticker_candles); snprintf(lines[i], 44, "Candlesticks: %s", tv); break;
        case R_MA: ma_text(tv, sizeof tv, s.ticker_ma); snprintf(lines[i], 44, "Moving average: %s", tv); break;
        case R_TIMEOUT:
          timeout_text(tv, sizeof tv, LIFE_TIMEOUT_MIN[sim_timeout_idx(tcode())]);
          snprintf(lines[i], 44, "Standby after: %s", tv);
          break;
      }
      items[i] = lines[i];
    }
    static char title[40];
    snprintf(title, sizeof title, "%s settings", sel_ == 4 ? "Maze solve" : anim::title(sel_));
    draw::menu_page(c, title, items, n, row_, sel_ == 5 && s.fire_loop ? "Set by Induce loop fire" : nullptr);
    if (!popup_) return;
    static char names[16][20];
    const char* list[16];
    const Row pr = r[row_];
    const int pn = pop_count(pr);
    for (int i = 0; i < pn; i++) {
      switch (pr) {
        case R_SIZE: snprintf(names[i], 20, "%u px", SIZES[i]); break;
        case R_FLIPS: snprintf(names[i], 20, "%s", FLIP_NAMES[i]); break;
        case R_LIGHTNING: snprintf(names[i], 20, "%u gens", fire_lightning_gens(FIRE_LIGHTNING_MIN + i)); break;
        case R_SPEED: speed_text(names[i], 20, i); break;
        case R_LEN: snprintf(names[i], 20, "%u gens", TICKER_LEN[i]); break;
        case R_MULT: snprintf(names[i], 20, "%s", TICKER_MULT_NAMES[i]); break;
        case R_CANDLE: candle_text(names[i], 20, i); break;
        case R_MA: ma_text(names[i], 20, i); break;
        default: timeout_text(names[i], 20, LIFE_TIMEOUT_MIN[i]); break;
      }
      list[i] = names[i];
    }
    draw::popup(c, list, pn, pop_sel_, pop_value(pr));
  }

  bool settings_event(Event e, bool turn) {
    Settings& s = settings();
    Row r[7];
    const uint8_t n = rows(r);
    if (row_ >= n) row_ = 0;
    const int d = e == Event::TurnCW ? 1 : -1;  // D039: CW = down
    if (popup_) {
      if (turn) {
        int v = pop_sel_ + d;
        if (v >= 0 && v < pop_count(r[row_])) pop_sel_ = v;
      } else if (e == Event::Click) {
        pop_set(r[row_], pop_sel_);
        popup_ = false;
      } else if (e == Event::Back) {
        popup_ = false;
      }
      return true;
    }
    if (turn) {
      int v = row_ + d;
      while (v >= 0 && v < n && row_off(r[v])) v += d;  // skip rows Induce loop fire sets
      if (v >= 0 && v < n) row_ = v;
    } else if (e == Event::Click) {
      switch (r[row_]) {
        case R_WRAP: s.sim_dead_edges[sel_] ^= 1; break;
        case R_LOOP: s.fire_loop ^= 1; break;
        case R_FIREWALL: s.fire_firewall ^= 1; break;
        default: popup_ = true; pop_sel_ = pop_value(r[row_]); break;
      }
    } else if (e == Event::Back) {
      settings_page_ = false;
      settings_save();  // writes flash only if something changed
      if (snapshot() != snap_) start();  // the grid or the walls changed: a new run
      else full_next_ = true;
    }
    return true;  // Action does nothing on the settings page
  }

  static constexpr int N_LIGHTNING = FIRE_LIGHTNING_MAX - FIRE_LIGHTNING_MIN + 1;
  uint32_t snap_ = 0;
  uint8_t row_ = 0;
  bool popup_ = false;
  int pop_sel_ = 0;
  uint8_t sel_ = 0;
  uint32_t hold_until_ = 0, caption_until_ = 0, icon_until_ = 0;
  bool full_next_ = true, info_ = false, settings_page_ = false, info_focus_ = true;
  uint8_t info_page_ = 0, info_pages_ = 1;
};

SimMode g_sim;
}  // namespace

Mode& sim_mode() { return g_sim; }
void sim_select(uint8_t i) { g_sim.select(i); }
