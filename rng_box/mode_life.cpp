// Game of Life (T009). Full-screen grid, one generation per screen update. The borders
// loop round (torus) unless "Loop borders" is off, then cells past the edge are dead.
// - Cells: 1, 2, 4, 8 or 16 px (D017); every cell of a new grid is one TRNG bit, so the
//   starting density is 50% (Q17 still open) and there is no PRNG anywhere (D019).
// - The next starting grid is drawn from the TRNG in the background as soon as a run
//   starts (D020). It is written to flash when Life is left (a 1 px grid takes about 14 s
//   to draw at the TRNG's 8.5 kbit/s, T020), read back and deleted on the next start.
// - End detection: Brent's algorithm on a look-ahead copy finds the first generation of
//   the final loop (mu) and its period (lambda), comparing whole grids (D021). The shown
//   run ends when it reaches mu: then a new run starts (setting), after the optional
//   stats card (D016).
// - Dial turn shows the gear (bottom right), the info icon above it (T032) and the
//   generation count (bottom left), all hidden 8 s after the last input (D016). The first
//   turn selects the gear; further turns move between gear and info. Click opens the
//   selected one (Life settings, or the info page on the rule); with them hidden, click
//   and Action start a new run. Info page: turn = page, click or Back = back to the run.
// - Save slots 0 to F hold the full starting grid, its cell size and its border mode
//   (D019), as files in the LittleFS area of flash, written only when the user saves.
// - Random flips (0.6.0): an optional rate of single-cell flips at random TRNG-picked
//   places. A run that has had a flip never ends by itself (the look-ahead cannot predict
//   future flips); click or Action starts a new one.
#include <LittleFS.h>
#include "draw.h"
#include "life_core.h"
#include "modes.h"
#include <trng.h>

namespace {
using namespace life;

constexpr uint32_t OVERLAY_MS = 8000, CARD_MS = 20000;
constexpr uint32_t LOOK_BUDGET_MS = 35, FILL_BUDGET_MS = 35, SEED_BUDGET_MS = 400;
const uint8_t SIZES[5] = {1, 2, 4, 8, 16};
constexpr uint32_t SLOT_MAGIC = 0x4546494C;  // "LIFE"

Grid g_cur, g_spare, g_start, g_next;

// reserved[0]: 1 = dead edges, 0 = borders loop (all slots saved before 0.6.0 have 0).
struct SlotHeader { uint32_t magic; uint8_t version, px, reserved[2]; uint16_t w, h; };

// Info page (T032).
const char* const INFO_TEXT =
    "Conway's Game of Life. Each generation, every cell counts its 8 neighbours, and all "
    "cells change at once:\n"
    "- a dead (white) cell is born with exactly 3;\n"
    "- a live (black) cell survives with 2 or 3, else it dies.\n\n"
    "Start: each cell is one bit from the hardware TRNG, so about half start alive.\n\n"
    "A run ends where the grid starts to repeat (the box looks ahead to find it). Random "
    "flips (a setting) flip cells picked by the TRNG; then a run never ends.\n\n"
    "Rule code: B3/S23 (B: born with, S: survives with).";

const char* const FLIP_NAMES[] = {"off", "1 per 100 gens", "1 per 10 gens", "1 per gen", "3 per gen", "10 per gen"};
static_assert(sizeof FLIP_NAMES / sizeof FLIP_NAMES[0] == sizeof LIFE_FLIP_PER100 / sizeof LIFE_FLIP_PER100[0], "");

Geom life_geom(int px) { return geom_for(px, !settings().life_dead_edges); }

bool fs_ready() {
  static bool tried = false, ok = false;
  if (!tried) { tried = true; ok = LittleFS.begin(); }
  return ok;
}

void slot_path(char* out, size_t n, int slot) { snprintf(out, n, slot < 0 ? "/life_next.bin" : "/life_%X.bin", slot & 15); }

bool grid_save(int slot, const Geom& g, const Grid& a) {
  if (!fs_ready()) return false;
  char p[20];
  slot_path(p, sizeof p, slot);
  File f = LittleFS.open(p, "w");
  if (!f) return false;
  SlotHeader h = {SLOT_MAGIC, 1, (uint8_t)g.px, {(uint8_t)(g.wrap ? 0 : 1), 0}, (uint16_t)g.w, (uint16_t)g.h};
  bool ok = f.write((const uint8_t*)&h, sizeof h) == sizeof h;
  for (int y = 0; ok && y < g.h; y++) ok = f.write((const uint8_t*)a.r[y], g.wpr * 4) == (size_t)g.wpr * 4;
  f.close();
  return ok;
}

// Returns the cell size stored in the slot (0 if empty or unreadable); fills a and dead
// (the slot's border mode) if given.
int grid_load(int slot, Grid* a, bool* dead = nullptr) {
  if (!fs_ready()) return 0;
  char p[20];
  slot_path(p, sizeof p, slot);
  File f = LittleFS.open(p, "r");
  if (!f) return 0;
  SlotHeader h;
  int px = 0;
  if (f.read((uint8_t*)&h, sizeof h) == sizeof h && h.magic == SLOT_MAGIC && h.version == 1) {
    Geom g = geom_for(h.px);
    if (g.w == h.w && g.h == h.h) {
      px = h.px;
      if (dead) *dead = h.reserved[0] == 1;
      for (int y = 0; a && y < g.h && px; y++)
        if (f.read((uint8_t*)a->r[y], g.wpr * 4) != (size_t)g.wpr * 4) px = 0;
    }
  }
  f.close();
  return px;
}

enum LifeItem : uint8_t { L_SIZE, L_WRAP, L_FLIPS, L_TIMEOUT, L_REGEN, L_COUNT, L_STATS, L_SAVE, L_LOAD, L_COUNT_ITEMS };
constexpr uint8_t MENU_ROWS = 7;  // rows that fit on the screen; the list scrolls

class LifeMode : public Mode {
 public:
  const char* title() const override { return "Game of Life"; }

  void enter() override {
    page_ = Page::Run;
    overlay_until_ = 0;
    geom_ = life_geom(settings().life_cell_px);
    if (pending_slot_ >= 0) {
      int s = pending_slot_;
      pending_slot_ = -1;
      if (start_from_slot(s)) return;
    }
    if (!next_.done()) restore_next();
    new_run();
  }

  void leave() override {
    // D020: keep a finished prefetch across power-off (written once, on leaving).
    if (next_.done() && !next_saved_) next_saved_ = grid_save(-1, geom_, g_next);
    settings_save();
  }

  void generate() override {
    if (page_ == Page::Run || page_ == Page::Card) new_run();
  }

  bool on_event(Event e) override {
    last_input_ = millis();
    switch (page_) {
      case Page::Seeding: return e != Event::Back;  // Back still leaves
      case Page::Card:
        if (e == Event::Click || e == Event::Action) { new_run(); return true; }
        return false;
      case Page::Run:
        if (e == Event::TurnCW || e == Event::TurnCCW) {
          // The first turn shows the overlay with the gear selected; then (D039) clockwise
          // goes down to the gear, counter-clockwise up to the info icon above it.
          info_focus_ = overlay_on() ? e == Event::TurnCCW : false;
          overlay_until_ = millis() + OVERLAY_MS;
          return true;
        }
        if (e == Event::Click && overlay_on()) {
          if (info_focus_) { page_ = Page::Info; info_page_ = 0; return true; }
          page_ = Page::Settings; sel_ = 0; editing_ = false; msg_[0] = 0; return true;
        }
        return false;  // click and Action: new run; Back: Home
      case Page::Info:
        if (e == Event::TurnCW || e == Event::TurnCCW) {
          int p = info_page_ + (e == Event::TurnCW ? 1 : -1);
          if (p >= 0 && p < info_pages_) info_page_ = p;
        } else if (e == Event::Click || e == Event::Back) {
          page_ = Page::Run;
          overlay_until_ = 0;
        }
        return true;  // Action does nothing here
      case Page::Settings: return settings_event(e);
    }
    return false;
  }

  bool tick(uint32_t now) override {
    switch (page_) {
      case Page::Seeding: {
        uint32_t before = seed_.percent();
        if (seed_.run(SEED_BUDGET_MS)) { begin_run(); return true; }
        return seed_.percent() / 20 != before / 20;  // progress screen every 20%
      }
      case Page::Card:
        background();
        if (now - card_since_ >= CARD_MS) { new_run(); return true; }
        return false;
      case Page::Settings:
      case Page::Info:
        background();
        return false;
      case Page::Run:
        break;
    }
    background();
    if (ended_ && settings().life_regen_on_loop) {  // D016 / D021: end of run
      if (settings().life_end_stats) { page_ = Page::Card; card_since_ = now; return true; }
      new_run();
      return true;
    }
    // One generation per screen update.
    step(geom_, g_cur, g_spare);
    copy(geom_, g_cur, g_spare);
    gen_++;
    random_flips();
    pop_ = population(geom_, g_cur);
    if (pop_ > peak_) { peak_ = pop_; peak_gen_ = gen_; }
    check_end();
    return true;
  }

  void render(GFXcanvas1& c) override {
    switch (page_) {
      case Page::Seeding: render_seeding(c); return;
      case Page::Card: render_card(c); return;
      case Page::Settings: render_settings(c); return;
      case Page::Info: info_pages_ = draw::text_page(c, "Game of Life", INFO_TEXT, info_page_); return;
      case Page::Run: break;
    }
    const int px = geom_.px;
    for (int y = 0; y < geom_.h; y++)
      for (int x = 0; x < geom_.w; x++)
        if (cell(g_cur, x, y)) {
          if (px == 1) c.drawPixel(geom_.ox + x, geom_.oy + y, draw::BLACK);
          else c.fillRect(geom_.ox + x * px, geom_.oy + y * px, px, px, draw::BLACK);
        }
    bool ov = overlay_on();
    if (ov || settings().life_always_count) {
      // With the gear shown, a second line says when (or whether) this run will end.
      char n[16], b[24], e[32] = "";
      draw::with_commas(n, sizeof n, gen_);
      snprintf(b, sizeof b, "gen %s", n);
      if (ov) end_status(e, sizeof e);
      const int16_t w = e[0] ? 240 : 150, hgt = e[0] ? 56 : 30;
      c.fillRect(0, c.height() - hgt, w, hgt, draw::WHITE);
      c.drawFastHLine(0, c.height() - hgt - 1, w, draw::BLACK);
      c.drawFastVLine(w, c.height() - hgt - 1, hgt + 1, draw::BLACK);
      if (e[0]) draw::text_at(c, e, 6, c.height() - 34, draw::FONT_SMALL);
      draw::text_at(c, b, 6, c.height() - 8, draw::FONT_SMALL);
    }
    if (ov) {
      c.fillRect(c.width() - 58, c.height() - 58, 58, 58, draw::WHITE);
      draw::gear(c, !info_focus_);
      draw::info_icon(c, info_focus_, true);
    }
  }

  Refresh refresh_hint() override {  // D015: full only when a new run starts
    Refresh r = full_next_ ? Refresh::Full : Refresh::NoFull;
    full_next_ = false;
    return r;
  }
  uint32_t idle_timeout_ms() const override {
    return LIFE_TIMEOUT_MIN[settings().life_timeout_idx] * 60UL * 1000UL;  // D017
  }
  bool full_refresh_on_leave() const override { return true; }  // D015
  void request_slot(uint8_t s) { pending_slot_ = s & 0x0F; }

 private:
  enum class Page : uint8_t { Seeding, Run, Card, Settings, Info };

  bool overlay_on() const { return overlay_until_ && (int32_t)(millis() - overlay_until_) < 0; }

  // Background work between screen updates: look-ahead, then the next grid.
  void background() {
    if (!flips_) finder_.run(LOOK_BUDGET_MS);  // a flipped run never ends: no look-ahead
    if (next_.active() && !next_.done()) next_.run(FILL_BUDGET_MS);
    trace_finder();
  }

  // Settings > Random flips: an accumulator in flips per 100 generations, so slow rates
  // are exact over time. Each flip is one cell picked uniformly by the TRNG.
  void random_flips() {
    const uint16_t per100 = LIFE_FLIP_PER100[settings().life_flip_idx];
    if (!per100) { flip_acc_ = 0; return; }
    flip_acc_ += per100;
    while (flip_acc_ >= 100) {
      flip_acc_ -= 100;
      flip(g_cur, (int)trng_uniform(geom_.w), (int)trng_uniform(geom_.h));
      if (!flips_++) Serial.printf("[life] first random flip at gen %lu: end detection off for this run\n", (unsigned long)gen_);
    }
  }

  void check_end() {
    if (ended_ || flips_ || finder_.state() != LoopFinder::State::Found) return;
    if (gen_ >= finder_.mu()) {
      ended_ = true;
      Serial.printf("[life] run %08lX ended at gen %lu (loop from gen %lu, period %lu)\n", (unsigned long)id_,
                    (unsigned long)gen_, (unsigned long)finder_.mu(), (unsigned long)finder_.lambda());
    }
  }

  // USB serial trace of the end search (bench diagnosis; nothing is sent anywhere else).
  void trace_finder() {
    LoopFinder::State st = finder_.state();
    if (st == last_state_) return;
    last_state_ = st;
    static const char* const N[] = {"idle", "searching", "found", "gave up"};
    Serial.printf("[life] run %08lX %d px %s: end search %s after %lu look-ahead steps, mu %lu, lambda %lu\n",
                  (unsigned long)id_, geom_.px, geom_.wrap ? "looped" : "dead edges", N[(int)st],
                  (unsigned long)finder_.steps(), (unsigned long)finder_.mu(), (unsigned long)finder_.lambda());
  }

  // Start a run from the prefetched grid if it is ready, else draw one now (with a
  // progress screen for the big sizes).
  void new_run() {
    geom_ = life_geom(settings().life_cell_px);
    if (next_.done() && next_geom_px_ == geom_.px) {
      copy(geom_, g_start, g_next);
      next_.cancel();
      next_saved_ = false;
      begin_run();
      return;
    }
    next_.cancel();
    seed_.begin(geom_, &g_start);
    page_ = Page::Seeding;
    if (seed_.run(SEED_BUDGET_MS)) begin_run();
  }

  void begin_run() {
    seed_.cancel();
    copy(geom_, g_cur, g_start);
    gen_ = 0;
    pop_ = peak_ = population(geom_, g_cur);
    peak_gen_ = 0;
    id_ = id_hash(geom_, g_start);
    ended_ = false;
    flips_ = 0;
    flip_acc_ = 0;
    last_state_ = LoopFinder::State::Idle;
    finder_.begin(geom_, &g_start);
    if (!next_.done() || next_geom_px_ != geom_.px) {  // D020: prefetch the next one now
      next_.begin(geom_, &g_next);
      next_geom_px_ = geom_.px;
      next_saved_ = false;
    }
    page_ = Page::Run;
    full_next_ = true;
  }

  bool start_from_slot(int slot) {
    bool dead = false;
    int px = grid_load(slot, &g_start, &dead);
    if (!px) return false;
    settings().life_cell_px = px;  // the slot carries its own cell size (D019)
    settings().life_dead_edges = dead;  // and its border mode (0.6.0)
    geom_ = life_geom(px);
    Serial.printf("[life] loaded slot %X: %d px, %s\n", slot & 15, px, dead ? "dead edges" : "looped borders");
    begin_run();
    return true;
  }

  void restore_next() {
    Grid* tmp = &g_next;
    int px = grid_load(-1, tmp);
    if (!px) return;
    char p[20];
    slot_path(p, sizeof p, -1);
    LittleFS.remove(p);  // a random grid is used once, never replayed by accident
    if (px != geom_.px) return;
    next_.mark_done(geom_for(px), &g_next);
    next_geom_px_ = px;
    next_saved_ = false;
  }

  bool settings_event(Event e) {
    Settings& s = settings();
    const bool turn = e == Event::TurnCW || e == Event::TurnCCW;
    const int d = e == Event::TurnCW ? 1 : -1;
    if (editing_) {  // pop-up list open (0.9.0): turn = move, click = choose, Back = close
      if (turn) {
        int v = pop_sel_ + d;
        if (v >= 0 && v < popup_count()) pop_sel_ = v;
      } else if (e == Event::Click) {
        editing_ = false;
        switch (sel_) {
          case L_SIZE: s.life_cell_px = SIZES[pop_sel_]; break;
          case L_TIMEOUT: s.life_timeout_idx = pop_sel_; break;
          case L_FLIPS: s.life_flip_idx = pop_sel_; break;
          case L_SAVE:
            slot_ = pop_sel_;
            snprintf(msg_, sizeof msg_, grid_save(slot_, geom_, g_start) ? "Saved this run's start to slot %X"
                                                                         : "Could not save slot %X", slot_);
            break;
          case L_LOAD:
            slot_ = pop_sel_;
            if (start_from_slot(slot_)) return true;
            snprintf(msg_, sizeof msg_, "Slot %X is empty", slot_);
            break;
        }
      } else if (e == Event::Back) {
        editing_ = false;
      }
      return true;
    }
    if (turn) {
      int v = sel_ + d;
      if (v >= 0 && v < L_COUNT_ITEMS) sel_ = v;
      msg_[0] = 0;
    } else if (e == Event::Click) {
      switch (sel_) {
        case L_WRAP: s.life_dead_edges = !s.life_dead_edges; break;
        case L_REGEN: s.life_regen_on_loop = !s.life_regen_on_loop; break;
        case L_COUNT: s.life_always_count = !s.life_always_count; break;
        case L_STATS: s.life_end_stats = !s.life_end_stats; break;
        default: open_popup(); break;
      }
    } else if (e == Event::Back) {
      settings_save();
      if (geom_for(s.life_cell_px).px != geom_.px) new_run();  // new size: new run
      else if (!s.life_dead_edges != geom_.wrap) {  // new borders: same start grid again
        geom_ = life_geom(geom_.px);
        begin_run();
      } else { page_ = Page::Run; full_next_ = true; }
      overlay_until_ = 0;
    }
    return true;  // Action does nothing on the settings page
  }

  static constexpr uint8_t N_TIMEOUT = sizeof LIFE_TIMEOUT_MIN / sizeof LIFE_TIMEOUT_MIN[0];
  static constexpr uint8_t N_FLIPS = sizeof LIFE_FLIP_PER100 / sizeof LIFE_FLIP_PER100[0];

  int popup_count() const {
    return sel_ == L_SIZE ? 5 : sel_ == L_TIMEOUT ? N_TIMEOUT : sel_ == L_FLIPS ? N_FLIPS : 16;
  }

  // The saved value, as an index into the pop-up list (-1: no dot).
  int popup_mark() const {
    const Settings& s = settings();
    if (sel_ == L_SIZE) { for (int i = 0; i < 5; i++) if (SIZES[i] == s.life_cell_px) return i; return -1; }
    if (sel_ == L_TIMEOUT) return s.life_timeout_idx;
    if (sel_ == L_FLIPS) return s.life_flip_idx;
    return -1;
  }

  void open_popup() {
    editing_ = true;
    int m = popup_mark();
    pop_sel_ = m >= 0 ? m : slot_;
    if (sel_ == L_SAVE || sel_ == L_LOAD)  // which slots hold a grid, read once per opening
      for (int i = 0; i < 16; i++) slot_px_[i] = grid_load(i, nullptr);
  }

  static void timeout_text(char* out, size_t n, uint16_t t) {
    if (t >= 60) snprintf(out, n, "%u h", t / 60); else snprintf(out, n, "%u min", t);
  }

  void render_popup(GFXcanvas1& c) {
    static char names[16][24];
    const char* items[16];
    const int n = popup_count();
    for (int i = 0; i < n; i++) {
      if (sel_ == L_SIZE) snprintf(names[i], 24, "%u px", SIZES[i]);
      else if (sel_ == L_TIMEOUT) timeout_text(names[i], 24, LIFE_TIMEOUT_MIN[i]);
      else if (sel_ == L_FLIPS) snprintf(names[i], 24, "%s", FLIP_NAMES[i]);
      else if (slot_px_[i]) snprintf(names[i], 24, "Slot %X (%d px)", i, slot_px_[i]);
      else snprintf(names[i], 24, "Slot %X (empty)", i);
      items[i] = names[i];
    }
    draw::popup(c, items, n, pop_sel_, popup_mark());
  }

  void end_status(char* out, size_t n) {
    char a[16];
    if (flips_) { snprintf(out, n, "flips on: no end"); return; }
    switch (finder_.state()) {
      case LoopFinder::State::Found:
        draw::with_commas(a, sizeof a, finder_.mu());
        if (!settings().life_regen_on_loop) snprintf(out, n, "loops from gen %s", a);
        else snprintf(out, n, "ends at gen %s", a);
        return;
      case LoopFinder::State::GaveUp: snprintf(out, n, "no end found"); return;
      default:
        draw::with_commas(a, sizeof a, finder_.steps());
        snprintf(out, n, "end: %s gens ahead", a);
        return;
    }
  }

  void render_settings(GFXcanvas1& c) {
    const Settings& s = settings();
    static char lines[L_COUNT_ITEMS][40];
    char tv[12];
    timeout_text(tv, sizeof tv, LIFE_TIMEOUT_MIN[s.life_timeout_idx]);
    snprintf(lines[L_SIZE], 40, "Cell size: %u px", s.life_cell_px);
    snprintf(lines[L_WRAP], 40, "Loop borders: %s", s.life_dead_edges ? "off" : "on");
    snprintf(lines[L_FLIPS], 40, "Random flips: %s", FLIP_NAMES[s.life_flip_idx]);
    snprintf(lines[L_TIMEOUT], 40, "Standby after: %s", tv);
    snprintf(lines[L_REGEN], 40, "New run at end: %s", s.life_regen_on_loop ? "on" : "off");
    snprintf(lines[L_COUNT], 40, "Always show gen: %s", s.life_always_count ? "on" : "off");
    snprintf(lines[L_STATS], 40, "End-of-run stats: %s", s.life_end_stats ? "on" : "off");
    snprintf(lines[L_SAVE], 40, "Save start to a slot");
    snprintf(lines[L_LOAD], 40, "Load a slot");
    const char* items[L_COUNT_ITEMS];
    for (uint8_t i = 0; i < L_COUNT_ITEMS; i++) items[i] = lines[i];
    draw::title(c, "Life settings");
    int first = sel_ - MENU_ROWS / 2;  // keep the selection mid-list while scrolling
    if (first > L_COUNT_ITEMS - MENU_ROWS) first = L_COUNT_ITEMS - MENU_ROWS;
    if (first < 0) first = 0;
    draw::menu(c, items + first, MENU_ROWS, sel_ - first, 50);
    if (editing_) render_popup(c);
    else if (msg_[0]) draw::text_centered(c, msg_, 296, draw::FONT_SMALL);
  }

  void render_seeding(GFXcanvas1& c) {
    char n[16], b[48];
    draw::title(c, "Game of Life");
    draw::with_commas(n, sizeof n, (uint32_t)geom_.w * geom_.h);
    snprintf(b, sizeof b, "Drawing %s random cells", n);
    draw::text_centered(c, b, 130, draw::FONT_SMALL);
    draw::text_centered(c, "from the hardware TRNG", 160, draw::FONT_SMALL);
    const int16_t x = 60, y = 190, w = 280, h = 24;
    c.drawRect(x, y, w, h, draw::BLACK);
    c.fillRect(x + 3, y + 3, (w - 6) * (int)seed_.percent() / 100, h - 6, draw::BLACK);
  }

  void render_card(GFXcanvas1& c) {
    char a[16], b[16], line[48];
    draw::title(c, "Run over");
    const uint32_t mu = finder_.mu(), lam = finder_.lambda();
    if (pop_ == 0) { draw::with_commas(a, sizeof a, mu); snprintf(line, sizeof line, "Died out at gen %s", a); }
    else if (lam == 1) { draw::with_commas(a, sizeof a, mu); snprintf(line, sizeof line, "Still life from gen %s", a); }
    else {
      draw::with_commas(a, sizeof a, mu);
      draw::with_commas(b, sizeof b, lam);
      snprintf(line, sizeof line, "Repeats every %s from gen %s", b, a);
    }
    draw::text_at(c, line, 14, 82, draw::FONT_SMALL);
    draw::with_commas(a, sizeof a, peak_);
    draw::with_commas(b, sizeof b, peak_gen_);
    snprintf(line, sizeof line, "Peak population %s (gen %s)", a, b);
    draw::text_at(c, line, 14, 116, draw::FONT_SMALL);
    draw::with_commas(a, sizeof a, pop_);
    snprintf(line, sizeof line, "Final population %s", a);
    draw::text_at(c, line, 14, 150, draw::FONT_SMALL);
    snprintf(line, sizeof line, "RNG Seed %08lX, %d px cells", (unsigned long)id_, geom_.px);
    draw::text_at(c, line, 14, 184, draw::FONT_SMALL);
    draw::text_centered(c, "click or Action: new run", 270, draw::FONT_SMALL);
  }

  Geom geom_ = geom_for(4);
  Page page_ = Page::Run;
  Filler seed_, next_;
  int next_geom_px_ = 0;
  bool next_saved_ = false;
  LoopFinder finder_;
  uint32_t gen_ = 0, pop_ = 0, peak_ = 0, peak_gen_ = 0, id_ = 0;
  uint32_t overlay_until_ = 0, last_input_ = 0, card_since_ = 0;
  bool ended_ = false, full_next_ = false, editing_ = false, info_focus_ = false;
  uint8_t info_page_ = 0, info_pages_ = 1;
  uint32_t flips_ = 0;
  uint16_t flip_acc_ = 0;
  LoopFinder::State last_state_ = LoopFinder::State::Idle;
  int pending_slot_ = -1;
  uint8_t sel_ = 0, slot_ = 0, pop_sel_ = 0;
  uint8_t slot_px_[16] = {};
  char msg_[48] = "";
};

LifeMode instance;
}  // namespace

Mode& life_mode() { return instance; }
void life_request_slot(uint8_t slot) { instance.request_slot(slot); }
