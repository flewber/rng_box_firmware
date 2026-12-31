#include "life_core.h"
#include <Arduino.h>
#include <string.h>
#include <trng.h>

namespace life {
static Grid look_a, look_b, look_c;  // Brent's tortoise, hare and scratch

Geom geom_for(int px, bool wrap) {
  if (px != 1 && px != 2 && px != 8 && px != 16) px = 4;
  Geom g;
  g.px = px;
  g.wrap = wrap;
  g.born = RULE_B3;
  g.survive = RULE_S23;
  g.w = MAX_W / px;
  g.h = MAX_H / px;
  g.wpr = (g.w + 31) / 32;
  g.ox = (MAX_W - g.w * px) / 2;
  g.oy = (MAX_H - g.h * px) / 2;
  return g;
}

void clear(const Geom& g, Grid& a) {
  for (int y = 0; y < g.h; y++) memset(a.r[y], 0, g.wpr * 4);
}

void copy(const Geom& g, Grid& dst, const Grid& src) {
  for (int y = 0; y < g.h; y++) memcpy(dst.r[y], src.r[y], g.wpr * 4);
}

bool equal(const Geom& g, const Grid& a, const Grid& b) {
  for (int y = 0; y < g.h; y++)
    if (memcmp(a.r[y], b.r[y], g.wpr * 4)) return false;
  return true;
}

static void unpack(const Geom& g, const uint32_t* row, uint8_t* out) {
  for (int x = 0; x < g.w; x++) out[x] = row[x >> 5] >> (x & 31) & 1;
}

void step(const Geom& g, const Grid& src, Grid& dst) {
  static uint8_t buf[3][MAX_W], cs[MAX_W];
  uint8_t *up = buf[0], *mid = buf[1], *dn = buf[2];
  if (g.wrap) unpack(g, src.r[g.h - 1], up);
  else memset(up, 0, g.w);  // dead row above the top edge
  unpack(g, src.r[0], mid);
  for (int y = 0; y < g.h; y++) {
    if (y + 1 < g.h) unpack(g, src.r[y + 1], dn);
    else if (g.wrap) unpack(g, src.r[0], dn);
    else memset(dn, 0, g.w);  // dead row below the bottom edge
    for (int x = 0; x < g.w; x++) cs[x] = up[x] + mid[x] + dn[x];
    uint32_t* out = dst.r[y];
    memset(out, 0, g.wpr * 4);
    for (int x = 0; x < g.w; x++) {
      int n = cs[x] - mid[x];
      if (x) n += cs[x - 1]; else if (g.wrap) n += cs[g.w - 1];
      if (x + 1 < g.w) n += cs[x + 1]; else if (g.wrap) n += cs[0];
      if ((mid[x] ? g.survive : g.born) >> n & 1) out[x >> 5] |= 1u << (x & 31);
    }
    uint8_t* t = up; up = mid; mid = dn; dn = t;
  }
}

uint32_t population(const Geom& g, const Grid& a) {
  uint32_t n = 0;
  for (int y = 0; y < g.h; y++)
    for (int i = 0; i < g.wpr; i++) n += __builtin_popcount(a.r[y][i]);
  return n;
}

uint32_t id_hash(const Geom& g, const Grid& a) {
  uint32_t h = 2166136261u;
  auto mix = [&](uint8_t b) { h = (h ^ b) * 16777619u; };
  mix((uint8_t)g.px);
  if (!g.wrap) mix(0xED);  // dead edges: a different run, so a different ID
  if (g.born != RULE_B3 || g.survive != RULE_S23) {  // another rule: a different run
    mix((uint8_t)g.born); mix((uint8_t)(g.born >> 8)); mix((uint8_t)g.survive); mix((uint8_t)(g.survive >> 8));
  }
  for (int y = 0; y < g.h; y++)
    for (int i = 0; i < g.wpr; i++)
      for (int k = 0; k < 4; k++) mix((uint8_t)(a.r[y][i] >> (8 * k)));
  return h;
}

void Filler::begin(const Geom& g, Grid* dst) {
  g_ = g;
  dst_ = dst;
  row_ = word_ = 0;
  done_ = false;
}

bool Filler::run(uint32_t budget_ms) {
  if (!dst_ || done_) return done_;
  uint32_t t0 = millis();
  const int last_bits = g_.w - 32 * (g_.wpr - 1);
  const uint32_t last_mask = last_bits >= 32 ? 0xFFFFFFFFu : (1u << last_bits) - 1;
  while (millis() - t0 < budget_ms) {
    bool last = word_ == g_.wpr - 1;
    // One TRNG bit per cell (50% density); the last word only draws the bits it needs.
    dst_->r[row_][word_] = last && last_bits < 32 ? trng_q_bits(last_bits) & last_mask : trng_q_u32();
    if (++word_ == g_.wpr) {
      word_ = 0;
      if (++row_ == g_.h) { done_ = true; break; }
    }
  }
  return done_;
}

uint32_t Filler::percent() const {
  if (done_) return 100;
  if (!dst_) return 0;
  return (uint32_t)((row_ * g_.wpr + word_) * 100UL / (g_.h * g_.wpr));
}

void LoopFinder::begin(const Geom& g, const Grid* start) {
  g_ = g;
  start_ = start;
  tort_ = &look_a;
  hare_ = &look_b;
  spare_ = &look_c;
  copy(g, *tort_, *start);
  copy(g, *hare_, *start);
  advance(hare_);
  power_ = lam_ = 1;
  mu_ = 0;
  steps_ = 1;
  phase_ = Phase::Lambda;
  state_ = State::Searching;
}

void LoopFinder::advance(Grid*& p) {
  step(g_, *p, *spare_);
  Grid* t = p; p = spare_; spare_ = t;
}

void LoopFinder::run(uint32_t budget_ms) {
  if (state_ != State::Searching) return;
  uint32_t t0 = millis();
  while (millis() - t0 < budget_ms) {
    if (steps_ > MAX_STEPS) { state_ = State::GaveUp; return; }
    switch (phase_) {
      case Phase::Lambda:
        if (equal(g_, *tort_, *hare_)) {  // period found: lam_
          copy(g_, *tort_, *start_);
          copy(g_, *hare_, *start_);
          left_ = lam_;
          phase_ = Phase::MuAdvance;
          break;
        }
        if (power_ == lam_) { copy(g_, *tort_, *hare_); power_ *= 2; lam_ = 0; }
        advance(hare_);
        lam_++;
        steps_++;
        break;
      case Phase::MuAdvance:  // hare goes lambda generations ahead
        if (left_) { advance(hare_); left_--; steps_++; }
        else { mu_ = 0; phase_ = Phase::MuWalk; }
        break;
      case Phase::MuWalk:
        if (equal(g_, *tort_, *hare_)) { state_ = State::Found; return; }
        advance(tort_);
        advance(hare_);
        mu_++;
        steps_ += 2;
        break;
    }
  }
}
}  // namespace life
