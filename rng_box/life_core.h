// Game of Life engine (T009): bit-packed grids (toroidal, or dead cells past the edges), one generation step, and the
// pieces the mode needs: population, an ID hash, filling a grid from the TRNG a little at
// a time (D019, D020), and Brent's cycle detection on a look-ahead copy (D021).
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace life {
constexpr int MAX_W = 400, MAX_H = 300, MAX_WPR = (MAX_W + 31) / 32;

struct Grid { uint32_t r[MAX_H][MAX_WPR]; };  // bits beyond the width are always 0

struct Geom {
  int px, w, h, wpr, ox, oy;  // cell size, cells across and down, words per row, pixel offsets
  bool wrap;                  // true: edges loop round (torus); false: cells past the edge are dead
  // Rule as bit masks over the live-neighbour count (bit n = n neighbours). Conway is
  // born 3, survives 2 or 3 (B3/S23); other Life-like rules (T028 demos) set these.
  uint16_t born, survive;
};
constexpr uint16_t RULE_B3 = 1u << 3, RULE_S23 = (1u << 2) | (1u << 3);
Geom geom_for(int px, bool wrap = true);  // px in {1, 2, 4, 8, 16}; borders split evenly (D017)

void clear(const Geom& g, Grid& a);
void copy(const Geom& g, Grid& dst, const Grid& src);
bool equal(const Geom& g, const Grid& a, const Grid& b);
void step(const Geom& g, const Grid& src, Grid& dst);
uint32_t population(const Geom& g, const Grid& a);
uint32_t id_hash(const Geom& g, const Grid& a);  // FNV-1a over the cells and the size
inline bool cell(const Grid& a, int x, int y) { return a.r[y][x >> 5] >> (x & 31) & 1; }
inline void flip(Grid& a, int x, int y) { a.r[y][x >> 5] ^= 1u << (x & 31); }

// Fills a grid with TRNG bits (50% density, one bit per cell), spread over many calls.
class Filler {
 public:
  void begin(const Geom& g, Grid* dst);
  bool run(uint32_t budget_ms);  // true once complete
  bool done() const { return done_; }
  bool active() const { return dst_ != nullptr; }
  void cancel() { dst_ = nullptr; done_ = false; }
  // The grid was filled elsewhere (read back from flash): mark it complete.
  void mark_done(const Geom& g, Grid* dst) { g_ = g; dst_ = dst; done_ = true; }
  uint32_t percent() const;

 private:
  Geom g_{};
  Grid* dst_ = nullptr;
  int row_ = 0, word_ = 0;
  bool done_ = false;
};

// Brent's algorithm on a copy of the run, a few generations per call. Finds mu (the first
// generation of the final loop) and lambda (its period) exactly, comparing whole grids.
class LoopFinder {
 public:
  enum class State : uint8_t { Idle, Searching, Found, GaveUp };
  void begin(const Geom& g, const Grid* start);
  void run(uint32_t budget_ms);
  State state() const { return state_; }
  uint32_t mu() const { return mu_; }
  uint32_t lambda() const { return lam_; }
  uint32_t steps() const { return steps_; }
  static constexpr uint32_t MAX_STEPS = 400000;

 private:
  void advance(Grid*& p);
  enum class Phase : uint8_t { Lambda, MuAdvance, MuWalk };
  Geom g_{};
  const Grid* start_ = nullptr;
  Grid *tort_ = nullptr, *hare_ = nullptr, *spare_ = nullptr;
  State state_ = State::Idle;
  Phase phase_ = Phase::Lambda;
  uint32_t power_ = 1, lam_ = 1, mu_ = 0, left_ = 0, steps_ = 0;
};
}  // namespace life
