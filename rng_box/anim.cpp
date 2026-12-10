// Life-like animation demos (T028). All randomness is read from the TRNG (D018, D019).
//  0-3  Life rule variants on the Life engine: HighLife, Day and Night, Seeds, Maze.
//  4    Langton's ants: 2 to 4 ants on a 200 x 150 torus, 400 steps per update.
//  5    Crystal growth (diffusion-limited aggregation): random walkers stick to a seed.
//       Throughput is bound by the TRNG (2 bits a walker step, about 8.5 kbit/s), so it
//       grows slowly: about 1,000 steps (0.25 s of TRNG) per update.
//  6    Maze: carved by a random depth-first search, then solved by a breadth-first flood
//       from top left to bottom right, then the path is drawn.
//  7    Forest fire: trees grow at random places, lightning strikes now and then, fire
//       spreads to the four neighbours.
// The finite ones (crystal, maze) hold the finished picture for about 10 s and start again.
#include "anim.h"
#include <string.h>
#include <trng.h>
#include "draw.h"
#include "life_core.h"

namespace anim {
namespace {
using draw::BLACK;
using draw::WHITE;

// ---------- shared memory (one demo runs at a time) ----------
life::Grid g_a, g_b;
life::Grid *cur = &g_a, *nxt = &g_b;
life::Geom geom{};
constexpr int SW = 200, SH = 150;  // largest byte grid used (ants, 2 px cells)
uint8_t st[SW * SH], st2[100 * 75];
uint16_t q[100 * 75];              // maze stack and BFS queue
uint8_t par[100 * 75];             // BFS: direction back to the parent
uint32_t count = 0;                // steps or frames, per demo
uint16_t hold = 0;                 // frames left to hold a finished picture

constexpr uint16_t B(int n) { return (uint16_t)(1u << n); }

// ---------- 0-3: Life rule variants ----------
struct Rule { const char* title; const char* cap; uint16_t born, survive; uint8_t px, blob; };
const Rule RULES[4] = {
    {"HighLife", "HighLife B36/S23: Life plus a replicator", B(3) | B(6), B(2) | B(3), 4, 0},
    {"Day and Night", "Day and Night B3678/S34678", B(3) | B(6) | B(7) | B(8), B(3) | B(4) | B(6) | B(7) | B(8), 4, 0},
    {"Seeds", "Seeds B2/S: every cell lives one gen", B(2), 0, 2, 8},
    {"Maze rule", "Maze B3/S12345 from a random blob", B(3), B(1) | B(2) | B(3) | B(4) | B(5), 2, 24},
};

void rule_start(const Rule& r) {
  geom = life::geom_for(r.px);
  geom.born = r.born;
  geom.survive = r.survive;
  life::clear(geom, *cur);
  int x0 = 0, y0 = 0, w = geom.w, h = geom.h;
  if (r.blob) { w = h = r.blob; x0 = (geom.w - w) / 2; y0 = (geom.h - h) / 2; }
  for (int y = y0; y < y0 + h; y++)
    for (int x = x0; x < x0 + w; x++)
      if (trng_bits(1)) cur->r[y][x >> 5] |= 1u << (x & 31);
}

bool rule_frame() {
  life::step(geom, *cur, *nxt);
  life::Grid* t = cur; cur = nxt; nxt = t;
  return true;
}

void rule_render(GFXcanvas1& c) {
  const int px = geom.px;
  for (int y = 0; y < geom.h; y++)
    for (int x = 0; x < geom.w; x++)
      if (life::cell(*cur, x, y)) c.fillRect(geom.ox + x * px, geom.oy + y * px, px, px, BLACK);
}

// ---------- 4: Langton's ants ----------
struct Ant { int16_t x, y; uint8_t d; };  // d: 0 up, 1 right, 2 down, 3 left
Ant ants[4];
uint8_t n_ants = 0;
constexpr int ANT_STEPS = 400;

void ants_start() {
  memset(st, 0, sizeof st);
  n_ants = 2 + trng_uniform(3);
  for (uint8_t i = 0; i < n_ants; i++)
    ants[i] = {(int16_t)(SW / 4 + trng_uniform(SW / 2)), (int16_t)(SH / 4 + trng_uniform(SH / 2)), (uint8_t)trng_bits(2)};
  count = 0;
}

bool ants_frame() {
  static const int8_t DX[4] = {0, 1, 0, -1}, DY[4] = {-1, 0, 1, 0};
  for (int s = 0; s < ANT_STEPS; s++)
    for (uint8_t i = 0; i < n_ants; i++) {
      Ant& a = ants[i];
      uint8_t& c = st[a.y * SW + a.x];
      a.d = c ? (a.d + 3) & 3 : (a.d + 1) & 3;  // white: turn right, black: turn left
      c ^= 1;
      a.x = (a.x + DX[a.d] + SW) % SW;
      a.y = (a.y + DY[a.d] + SH) % SH;
    }
  count += ANT_STEPS;
  return true;
}

void ants_render(GFXcanvas1& c) {
  for (int y = 0; y < SH; y++)
    for (int x = 0; x < SW; x++)
      if (st[y * SW + x]) c.fillRect(x * 2, y * 2, 2, 2, BLACK);
  for (uint8_t i = 0; i < n_ants; i++) {  // ant: a ring 8 px across
    c.fillRect(ants[i].x * 2 - 3, ants[i].y * 2 - 3, 8, 8, BLACK);
    c.fillRect(ants[i].x * 2 - 1, ants[i].y * 2 - 1, 4, 4, WHITE);
  }
}

// ---------- 5: crystal growth (DLA), 4 px cells, 100 x 75 ----------
constexpr int CW = 100, CH = 75, CX = CW / 2, CY = CH / 2, C_MAX_R = CH / 2 - 3;
constexpr int DLA_STEPS = 1000;
int16_t wx, wy, crad;
bool walker = false;

int cheb(int x, int y) { int a = x > CX ? x - CX : CX - x, b = y > CY ? y - CY : CY - y; return a > b ? a : b; }

void dla_spawn() {  // a random point on the square ring at crad + 2
  int s = crad + 2, k = trng_uniform(8 * s);
  if (k < 2 * s) { wx = CX - s + k; wy = CY - s; }
  else if (k < 4 * s) { wx = CX + s; wy = CY - s + (k - 2 * s); }
  else if (k < 6 * s) { wx = CX + s - (k - 4 * s); wy = CY + s; }
  else { wx = CX - s; wy = CY + s - (k - 6 * s); }
  walker = true;
}

void dla_start() {
  memset(st, 0, CW * CH);
  st[CY * CW + CX] = 1;
  crad = 1;
  walker = false;
  hold = 0;
  count = 0;
}

bool dla_frame() {
  if (hold) { if (--hold == 0) dla_start(); return hold == 0; }
  static const int8_t DX[4] = {0, 1, 0, -1}, DY[4] = {-1, 0, 1, 0};
  bool grew = false;
  for (int s = 0; s < DLA_STEPS; s++) {
    if (!walker) dla_spawn();
    uint8_t d = trng_bits(2);
    wx += DX[d];
    wy += DY[d];
    if (wx < 1 || wy < 1 || wx >= CW - 1 || wy >= CH - 1 || cheb(wx, wy) > 2 * crad + 6) { walker = false; continue; }
    bool touch = false;
    for (int dy = -1; dy <= 1 && !touch; dy++)
      for (int dx = -1; dx <= 1; dx++)
        if (st[(wy + dy) * CW + wx + dx]) { touch = true; break; }
    if (!touch) continue;
    st[wy * CW + wx] = 1;
    walker = false;
    grew = true;
    count++;
    int r = cheb(wx, wy);
    if (r > crad) crad = r;
    if (crad >= C_MAX_R) { hold = 20; return true; }
  }
  return grew;
}

void dla_render(GFXcanvas1& c) {
  for (int y = 0; y < CH; y++)
    for (int x = 0; x < CW; x++)
      if (st[y * CW + x]) c.fillRect(x * 4, y * 4, 4, 4, BLACK);
}

// ---------- 6: maze, 4 px units, 99 x 75 units = 49 x 37 maze cells ----------
// st: 1 wall, 0 open, 2 reached by the flood, 3 on the solution path.
constexpr int UW = 99, UH = 75, MW = 49, MH = 37, MOX = 2;
constexpr int CARVE_STEPS = 80, FLOOD_STEPS = 140;
enum class MazePhase : uint8_t { Carve, Flood, Done };
MazePhase phase;
int sp, qh, qt;

int unit(int mx, int my) { return (2 * my + 1) * UW + 2 * mx + 1; }

void maze_start() {
  memset(st, 1, UW * UH);
  int m = trng_uniform(MW * MH);
  st[unit(m % MW, m / MW)] = 0;
  q[0] = m;
  sp = 1;
  phase = MazePhase::Carve;
  hold = 0;
}

bool maze_frame() {
  static const int8_t DX[4] = {0, 1, 0, -1}, DY[4] = {-1, 0, 1, 0};
  if (phase == MazePhase::Done) {
    if (--hold == 0) { maze_start(); return true; }
    return false;
  }
  if (phase == MazePhase::Carve) {
    for (int s = 0; s < CARVE_STEPS && sp; s++) {
      int m = q[sp - 1], mx = m % MW, my = m / MW;
      uint8_t opts[4], n = 0;
      for (uint8_t d = 0; d < 4; d++) {
        int nx = mx + DX[d], ny = my + DY[d];
        if (nx >= 0 && ny >= 0 && nx < MW && ny < MH && st[unit(nx, ny)] == 1) opts[n++] = d;
      }
      if (!n) { sp--; continue; }
      uint8_t d = opts[trng_uniform(n)];
      int nx = mx + DX[d], ny = my + DY[d];
      st[unit(mx, my) + DY[d] * UW + DX[d]] = 0;  // the wall between
      st[unit(nx, ny)] = 0;
      q[sp++] = ny * MW + nx;
    }
    if (!sp) {  // carved: start the flood at the top left
      phase = MazePhase::Flood;
      qh = qt = 0;
      int s0 = unit(0, 0);
      st[s0] = 2;
      q[qt++] = s0;
    }
    return true;
  }
  const int goal = unit(MW - 1, MH - 1);
  for (int s = 0; s < FLOOD_STEPS && qh < qt; s++) {
    int u = q[qh++];
    if (u == goal) {
      for (int v = goal; v != unit(0, 0);) {  // trace back along the parents
        st[v] = 3;
        uint8_t d = par[v];
        v -= DY[d] * UW + DX[d];
      }
      st[unit(0, 0)] = 3;
      for (int i = 0; i < UW * UH; i++) if (st[i] == 2) st[i] = 0;  // clear the flood: only the path stays
      phase = MazePhase::Done;
      hold = 20;
      return true;
    }
    for (uint8_t d = 0; d < 4; d++) {
      int v = u + DY[d] * UW + DX[d];
      if (st[v] == 0) { st[v] = 2; par[v] = d; q[qt++] = v; }
    }
  }
  return true;
}

void maze_render(GFXcanvas1& c) {
  for (int y = 0; y < UH; y++)
    for (int x = 0; x < UW; x++) {
      uint8_t v = st[y * UW + x];
      int16_t X = MOX + x * 4, Y = y * 4;
      if (v == 1) c.fillRect(X, Y, 4, 4, BLACK);
      else if (v == 2) c.drawPixel(X + 1, Y + 1, BLACK);  // flood: a light dot
      else if (v == 3) {                                   // path: a 2 px line
        c.fillRect(X + 1, Y + 1, 2, 2, BLACK);
        if (x + 1 < UW && st[y * UW + x + 1] == 3) c.fillRect(X + 1, Y + 1, 6, 2, BLACK);
        if (y + 1 < UH && st[(y + 1) * UW + x] == 3) c.fillRect(X + 1, Y + 1, 2, 6, BLACK);
      }
    }
}

// ---------- 7: forest fire, 4 px cells, 100 x 75 ----------
// st: 0 empty, 1 tree, 2 burning.
constexpr int FW = 100, FH = 75, GROW_PER_FRAME = 90, LIGHTNING_ONE_IN = 12;

void fire_strike() {
  for (int t = 0; t < 30; t++) {  // a few tries to hit a tree
    int i = trng_uniform(FW * FH);
    if (st[i] == 1) { st[i] = 2; return; }
  }
}

void fire_start() {
  for (int i = 0; i < FW * FH; i++) st[i] = trng_bits(2) != 0;  // 75% trees: dense enough for big fires
  fire_strike();
}

void fire_spread() {
  memcpy(st2, st, FW * FH);
  for (int y = 0; y < FH; y++)
    for (int x = 0; x < FW; x++) {
      int i = y * FW + x;
      if (st2[i] == 2) st[i] = 0;
      else if (st2[i] == 1 && ((x && st2[i - 1] == 2) || (x + 1 < FW && st2[i + 1] == 2) ||
                               (y && st2[i - FW] == 2) || (y + 1 < FH && st2[i + FW] == 2)))
        st[i] = 2;
    }
}

bool fire_frame() {
  fire_spread();
  fire_spread();
  for (int k = 0; k < GROW_PER_FRAME; k++) {
    int i = trng_uniform(FW * FH);
    if (st[i] == 0) st[i] = 1;
  }
  if (trng_uniform(LIGHTNING_ONE_IN) == 0) fire_strike();
  return true;
}

void fire_render(GFXcanvas1& c) {
  for (int y = 0; y < FH; y++)
    for (int x = 0; x < FW; x++) {
      uint8_t v = st[y * FW + x];
      int16_t X = x * 4, Y = y * 4;
      if (v == 1) c.fillRect(X, Y, 3, 3, BLACK);  // tree: 3 x 3 with a gap
      else if (v == 2)                            // fire: an X
        for (int k = 0; k < 4; k++) { c.drawPixel(X + k, Y + k, BLACK); c.drawPixel(X + 3 - k, Y + k, BLACK); }
    }
}

const char* const TITLES[COUNT] = {RULES[0].title, RULES[1].title, RULES[2].title, RULES[3].title,
                                   "Langton's ants", "Crystal growth", "Maze: make and solve", "Forest fire"};
const char* const CAPS[COUNT - 4] = {"Langton's ants: white turn right, black left", "Crystal growth: random walkers stick",
                                     "Maze: random carve, then flood fill solve", "Forest fire: grow, lightning, burn"};
}  // namespace

const char* title(uint8_t i) { return i < COUNT ? TITLES[i] : ""; }
const char* caption(uint8_t i) { return i < 4 ? RULES[i].cap : i < COUNT ? CAPS[i - 4] : ""; }

void start(uint8_t i) {
  switch (i) {
    case 0: case 1: case 2: case 3: rule_start(RULES[i]); break;
    case 4: ants_start(); break;
    case 5: dla_start(); break;
    case 6: maze_start(); break;
    case 7: fire_start(); break;
  }
}

bool frame(uint8_t i) {
  switch (i) {
    case 0: case 1: case 2: case 3: return rule_frame();
    case 4: return ants_frame();
    case 5: return dla_frame();
    case 6: return maze_frame();
    case 7: return fire_frame();
  }
  return false;
}

void render(uint8_t i, GFXcanvas1& c) {
  switch (i) {
    case 0: case 1: case 2: case 3: rule_render(c); break;
    case 4: ants_render(c); break;
    case 5: dla_render(c); break;
    case 6: maze_render(c); break;
    case 7: fire_render(c); break;
  }
}
}  // namespace anim
