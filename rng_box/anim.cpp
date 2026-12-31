// Life-like animation demos (T028). All randomness is read from the TRNG (D018, D019).
//  0-2  Life rule variants on the Life engine: Day and Night, Seeds, Maze. They end when
//       the grid repeats (frozen or blinking), T033.
//  3    Crystal growth (diffusion-limited aggregation): random walkers stick to a seed.
//       Throughput is bound by the TRNG (2 bits a walker step, about 8.5 kbit/s): about
//       1,000 steps (0.25 s of TRNG) per update. A walker far from the crystal jumps
//       most of the way in one step, so big crystals do not slow down. It grows until
//       it nearly reaches the left and right edges (about 2 to 3 min).
//  4    Maze: carved by a random depth-first search, then solved by a breadth-first flood
//       (drawn grey) from top left to bottom right; then only the path stays grey.
//  5    Forest fire: trees grow at random places, lightning strikes now and then, fire
//       spreads to the four neighbours.
// The finite ones (rules once they repeat, crystal, maze) hold the finished picture for HOLD_MS and start again.
// (Langton's ants removed in T031 and HighLife in T032, Alec 2026-12-17.)
// Each one has an info page (info(), T032): its rule, and where its randomness goes.
#include "anim.h"
#include <Arduino.h>
#include <math.h>
#include <string.h>
#include <trng.h>
#include "draw.h"
#include "life_core.h"
#include "settings.h"

namespace anim {
namespace {
using draw::BLACK;
using draw::WHITE;

// ---------- shared memory (one demo runs at a time) ----------
life::Grid g_a, g_b;
life::Grid *cur = &g_a, *nxt = &g_b;
life::Geom geom{};
constexpr int SW = 100, SH = 75;   // largest byte grid used (4 px cells)
constexpr int MAZE_MAX = 200 * 150;  // D099: the maze at 2 px (199 x 149 units)
uint8_t st[MAZE_MAX], st2[SW * SH];
uint16_t q[MAZE_MAX];              // maze stack and BFS queue
uint8_t par[MAZE_MAX];             // BFS: direction back to the parent
uint32_t count = 0;                // steps or frames, per demo
uint32_t done_at = 0;              // millis() when a finite demo finished; 0 while running
constexpr uint32_t HOLD_MS = 6000;  // how long a finished crystal or maze stays up

// Finished and held long enough? (tick() runs every loop pass, so the hold is timed,
// not counted in frames: a frame that changes nothing costs microseconds.)
bool hold_over() { return done_at && millis() - done_at >= HOLD_MS; }

constexpr uint16_t B(int n) { return (uint16_t)(1u << n); }

// ---------- 0-2: Life rule variants ----------
struct Rule { const char* title; const char* cap; uint16_t born, survive; uint8_t px, blob; };
const Rule RULES[3] = {
    {"Day and Night", "Day and Night B3678/S34678", B(3) | B(6) | B(7) | B(8), B(3) | B(4) | B(6) | B(7) | B(8), 4, 0},
    {"Seeds", "Seeds B2/S: every cell lives one gen", B(2), 0, 2, 8},
    {"Maze rule", "Maze B3/S12345 from a random blob", B(3), B(1) | B(2) | B(3) | B(4) | B(5), 2, 24},
};

// End (T033): a grid that repeats one of the last HIST generations (frozen, blinking, or
// all dead) has nothing more to show: hold it HOLD_MS, then start a new one. Compared by
// the 32-bit ID hash (life_core); a false match (about 1 in 70 million per update) would
// only end a run early. A run that keeps changing (Day and Night often does) never ends.
constexpr int HIST = 64;
uint32_t hist[HIST];
const Rule* rule = nullptr;

uint16_t flip_acc = 0;  // D066 random flips: accumulator in flips per 128 generations (D098)
uint32_t flips = 0;     // flips this run; a run with any never ends by itself

// ---------- 6: Merry Christmas (D071, Alec 2026-12-24; T045 "plate-halo") ----------
// Maze rule on 4 px cells around a frozen block: "MERRY CHRISTMAS" / "UNCLE KEVIN" as white
// 1-cell corridors in a solid black plate (the text's box plus 2 cells). Each generation
// the plate is put back, so its cells never change but still count as neighbours. The maze
// starts from a 2-cell band of TRNG bits round the plate and fills the screen; when it stops
// changing it is held 6 s, then a new one (as every rule demo).
const Rule XMAS = {"Merry Christmas", "", B(3), B(1) | B(2) | B(3) | B(4) | B(5), 4, 0};
bool xmas() { return rule == &XMAS; }
struct Glyph { char c; const char* rows[7]; };
const Glyph FONT5x7[] = {  // straight 1-cell strokes, so letters read as maze corridors
    {'M', {"#####", "#.#.#", "#.#.#", "#.#.#", "#.#.#", "#.#.#", "#.#.#"}},
    {'E', {"#####", "#....", "#....", "####.", "#....", "#....", "#####"}},
    {'R', {"####.", "#...#", "#...#", "####.", "#.#..", "#..#.", "#...#"}},
    {'Y', {"#...#", "#...#", "#...#", "#####", "..#..", "..#..", "..#.."}},
    {'C', {"#####", "#....", "#....", "#....", "#....", "#....", "#####"}},
    {'H', {"#...#", "#...#", "#...#", "#####", "#...#", "#...#", "#...#"}},
    {'I', {"###", ".#.", ".#.", ".#.", ".#.", ".#.", "###"}},
    {'S', {"#####", "#....", "#....", "#####", "....#", "....#", "#####"}},
    {'T', {"#####", "..#..", "..#..", "..#..", "..#..", "..#..", "..#.."}},
    {'A', {"#####", "#...#", "#...#", "#####", "#...#", "#...#", "#...#"}},
    {'U', {"#...#", "#...#", "#...#", "#...#", "#...#", "#...#", "#####"}},
    {'N', {"###.#", "#.#.#", "#.#.#", "#.#.#", "#.#.#", "#.#.#", "#.###"}},
    {'L', {"#....", "#....", "#....", "#....", "#....", "#....", "#####"}},
    {'K', {"#...#", "#..#.", "#.#..", "##...", "#.#..", "#..#.", "#...#"}},
    {'V', {"#...#", "#...#", "#...#", "#...#", "#...#", ".#.#.", "..#.."}},
    {' ', {"..", "..", "..", "..", "..", "..", ".."}},
};
const char* const XMAS_LINES[2] = {"MERRY CHRISTMAS", "UNCLE KEVIN"};
constexpr int X_GAP = 1, X_LINE_GAP = 3, X_PAD = 2;
const Glyph* glyph(char ch) {
  for (const Glyph& g : FONT5x7) if (g.c == ch) return &g;
  return &FONT5x7[sizeof FONT5x7 / sizeof FONT5x7[0] - 1];
}
int line_w(const char* t) {
  int w = 0;
  for (const char* p = t; *p; p++) w += (int)strlen(glyph(*p)->rows[0]) + (p[1] ? X_GAP : 0);
  return w;
}
// st[] marks the plate: 1 = frozen live (wall), 2 = frozen dead (a letter's corridor), 0 = free.
int px0, py0, pw, ph;  // the plate, in cells
void xmas_mask() {
  memset(st, 0, SW * SH);
  const int tw = line_w(XMAS_LINES[0]) > line_w(XMAS_LINES[1]) ? line_w(XMAS_LINES[0]) : line_w(XMAS_LINES[1]);
  const int th = 7 * 2 + X_LINE_GAP;
  const int ox = (geom.w - tw) / 2, oy = (geom.h - th) / 2;
  px0 = ox - X_PAD; py0 = oy - X_PAD; pw = tw + 2 * X_PAD; ph = th + 2 * X_PAD;
  for (int y = py0; y < py0 + ph; y++)
    for (int x = px0; x < px0 + pw; x++) st[y * SW + x] = 1;
  for (int l = 0; l < 2; l++) {
    int x = ox + (tw - line_w(XMAS_LINES[l])) / 2;
    const int y = oy + l * (7 + X_LINE_GAP);
    for (const char* p = XMAS_LINES[l]; *p; p++) {
      const Glyph* g = glyph(*p);
      const int gw = (int)strlen(g->rows[0]);
      for (int r = 0; r < 7; r++)
        for (int k = 0; k < gw; k++)
          if (g->rows[r][k] == '#') st[(y + r) * SW + x + k] = 2;
      x += gw + X_GAP;
    }
  }
}
void xmas_apply(life::Grid& g) {  // put the plate back
  for (int y = py0; y < py0 + ph; y++)
    for (int x = px0; x < px0 + pw; x++) {
      const uint32_t m = 1u << (x & 31);
      if (st[y * SW + x] == 1) g.r[y][x >> 5] |= m; else g.r[y][x >> 5] &= ~m;
    }
}
void xmas_seed(life::Grid& g) {  // a 50% TRNG band, 2 cells wide, round the plate
  for (int y = py0 - 2; y < py0 + ph + 2; y++)
    for (int x = px0 - 2; x < px0 + pw + 2; x++) {
      if (x >= px0 && x < px0 + pw && y >= py0 && y < py0 + ph) continue;
      if (x < 0 || y < 0 || x >= geom.w || y >= geom.h) continue;
      if (trng_q_bits(1)) g.r[y][x >> 5] |= 1u << (x & 31);
    }
}

// ---------- 7: Stock ticker (D074, Alec 2026-12-24) ----------
// A random walk: each generation one TRNG bit moves the value one step up or down. The
// graph shows the last N generations (setting), newest at the right edge with an arrow
// head along the last move; older points shift left and drop off. No axes; the height is
// scaled to the lowest and highest visible value. Never ends.
constexpr int TK_MAX = 512;  // the longest history (D078)
float tk[TK_MAX];     // ring buffer of values
int tk_head = 0, tk_n = 0;
float tk_v = 0;
uint32_t tk_last_ms = 0;
int8_t tk_dir = 0;    // the last move: +1 up, -1 down
uint16_t tk_run = 0;  // moves in a row in that direction
void tk_push(float v) { tk[tk_head] = v; tk_head = (tk_head + 1) % TK_MAX; if (tk_n < TK_MAX) tk_n++; }
float tk_at(int back) { return tk[(tk_head - 1 - back + 2 * TK_MAX) % TK_MAX]; }  // 0 = newest
void ticker_start() { tk_head = tk_n = 0; tk_v = 0; tk_dir = 0; tk_run = 0; tk_push(0); count = 0; tk_last_ms = millis(); }
bool ticker_frame() {
  const uint32_t every = TICKER_STEP_MS[settings().ticker_speed < TICKER_SPEED_COUNT ? settings().ticker_speed : 0];
  if (every && millis() - tk_last_ms < every) return false;
  tk_last_ms = millis();
  // D075: a run of moves the same way grows by the multiplier each time (capped so a very
  // long run at 2x cannot overflow; 2^20 steps is already far off any useful scale).
  const int8_t d = trng_q_bits(1) ? 1 : -1;
  tk_run = d == tk_dir && tk_run < 20 ? tk_run + 1 : (d == tk_dir ? tk_run : 1);
  tk_dir = d;
  const uint8_t mi = settings().ticker_mult < TICKER_MULT_COUNT ? settings().ticker_mult : 0;
  tk_v += d * powf(TICKER_MULT[mi], (float)(tk_run - 1));
  tk_push(tk_v);
  count++;
  return true;
}
void ticker_render(GFXcanvas1& c) {
  const int W = c.width(), H = c.height();
  const int L = TICKER_LEN[ticker_len_idx(settings().ticker_len)];
  const int n = tk_n < L ? tk_n : L;
  float lo = tk_at(0), hi = lo;
  for (int k = 1; k < n; k++) { const float v = tk_at(k); if (v < lo) lo = v; if (v > hi) hi = v; }
  // A minimum span (a tenth of the history, at least 8 steps), centred on the data, so the
  // first few moves do not swing across the whole screen.
  const float span_min = L / 10 > 8 ? L / 10 : 8;
  if (hi - lo < span_min) { const float mid = (lo + hi) / 2; lo = mid - span_min / 2; hi = lo + span_min; }
  const float top = 24, bot = H - 40;  // clear of the name strip along the bottom
  const float xt = W - 22, sp = (xt - 4) / (float)(L > 1 ? L - 1 : 1);
  auto X = [&](int back) { return xt - back * sp; };
  auto Y = [&](float v) { return bot - (v - lo) * (bot - top) / (hi - lo); };
  const Settings& st_ = settings();
  const int G = TICKER_CANDLE[st_.ticker_candles < TICKER_CANDLE_COUNT ? st_.ticker_candles : 0];
  if (!G) {
    for (int k = n - 1; k > 0; k--) {  // oldest to newest, 3 px thick
      const int16_t x0 = (int16_t)X(k), y0 = (int16_t)Y(tk_at(k)), x1 = (int16_t)X(k - 1), y1 = (int16_t)Y(tk_at(k - 1));
      static const int8_t OFF[5][2] = {{0, 0}, {0, 1}, {0, -1}, {1, 0}, {-1, 0}};
      for (auto& o : OFF) c.drawLine(x0 + o[0], y0 + o[1], x1 + o[0], y1 + o[1], BLACK);
    }
  } else {
    // D076 candlesticks: every G generations, counted from the first one, make one candle:
    // open = the close before it, close = its last value, high and low over the group.
    // Rising: hollow body; falling: filled. The newest candle may still be growing.
    const int gen_new = (int)count, gen_old = gen_new - (n - 1);
    const float cw = G * sp - 2 > 1 ? G * sp - 2 : 1;
    for (int g0 = gen_old - ((gen_old % G) + G) % G; g0 <= gen_new; g0 += G) {
      const int a0 = g0 > gen_old ? g0 : gen_old, a1 = g0 + G - 1 < gen_new ? g0 + G - 1 : gen_new;
      if (a1 < a0) continue;
      const float open = tk_at(gen_new - (a0 > gen_old ? a0 - 1 : a0)), close = tk_at(gen_new - a1);
      float h = open, l = open;
      for (int gi = a0; gi <= a1; gi++) { const float v = tk_at(gen_new - gi); if (v > h) h = v; if (v < l) l = v; }
      const float xc = (X(gen_new - a0) + X(gen_new - a1)) / 2;
      const int16_t xl = (int16_t)(xc - cw / 2), w = (int16_t)cw;
      c.drawFastVLine((int16_t)xc, (int16_t)Y(h), (int16_t)(Y(l) - Y(h)) + 1, BLACK);
      const int16_t yt = (int16_t)Y(open > close ? open : close), yb = (int16_t)Y(open > close ? close : open);
      const int16_t bh = yb - yt + 1 > 2 ? yb - yt + 1 : 2;
      if (close < open) c.fillRect(xl, yt, w, bh, BLACK);
      else { c.fillRect(xl, yt, w, bh, WHITE); c.drawRect(xl, yt, w, bh, BLACK); c.drawFastVLine((int16_t)xc, (int16_t)Y(h), (int16_t)(Y(l) - Y(h)) + 1, BLACK); c.fillRect(xl + 1, yt + 1, w > 2 ? w - 2 : 0, bh > 2 ? bh - 2 : 0, WHITE); }
    }
  }
  // D076 moving average: the mean of the last M values at each point, as a 2 px grey line.
  const int M = TICKER_MA[st_.ticker_ma < TICKER_MA_COUNT ? st_.ticker_ma : 0];
  if (M) {
    auto ma = [&](int back) { float t = 0; for (int j = 0; j < M; j++) t += tk_at(back + j); return t / M; };
    for (int k = n - 1; k > 0; k--) {
      if (k + M > tk_n) continue;
      const float x0 = X(k), y0 = Y(ma(k)), x1 = X(k - 1), y1 = Y(ma(k - 1));
      const int steps = (int)(fabsf(x1 - x0) > fabsf(y1 - y0) ? fabsf(x1 - x0) : fabsf(y1 - y0)) / 2 + 1;
      for (int i = 0; i <= steps; i++) {
        const float t = (float)i / steps;
        draw::grey(c, (int16_t)(x0 + (x1 - x0) * t), (int16_t)(y0 + (y1 - y0) * t), 2, 2);
      }
    }
  }
  if (G) return;  // D078: no arrow head over candlesticks
  // Arrow head at the tip, along the last move (flat to the right before the first move).
  float ux = 1, uy = 0;
  if (n > 1) {
    const float dx = sp, dy = Y(tk_at(0)) - Y(tk_at(1)), len = sqrtf(dx * dx + dy * dy);
    ux = dx / len; uy = dy / len;
  }
  const float bx = xt, by = Y(tk_at(0)), ax = bx + ux * 16, ay = by + uy * 16;
  c.fillTriangle((int16_t)ax, (int16_t)ay, (int16_t)(bx - uy * 9 - ux * 4), (int16_t)(by + ux * 9 - uy * 4),
                 (int16_t)(bx + uy * 9 - ux * 4), (int16_t)(by - ux * 9 - uy * 4), BLACK);
}

uint8_t rule_index(const Rule& r) { return (uint8_t)(&r - RULES); }
uint8_t rule_px(uint8_t i) { const uint8_t v = settings().sim_cell_px[i]; return v ? v : RULES[i].px; }

void rule_start(const Rule& r) {
  rule = &r;
  flip_acc = 0;
  flips = 0;
  if (xmas()) {
    geom = life::geom_for(4, true);
    geom.born = r.born;
    geom.survive = r.survive;
    life::clear(geom, *cur);
    xmas_mask();
    xmas_seed(*cur);
    xmas_apply(*cur);
    count = 0;
    done_at = 0;
    return;
  }
  const uint8_t ri = rule_index(r);
  geom = life::geom_for(rule_px(ri), !settings().sim_dead_edges[ri]);
  geom.born = r.born;
  geom.survive = r.survive;
  life::clear(geom, *cur);
  int x0 = 0, y0 = 0, w = geom.w, h = geom.h;
  if (r.blob) {  // never bigger than the grid (16 px cells: 25 x 18)
    // D109: Maze rule's patch shrinks with the cell size (24 cells at 2 px, 12 at 4 px, 6 at
    // 8 px, 4 at 16 px), so bigger cells keep room to grow; Seeds keeps its 8 x 8.
    int blob = r.blob;
    if (ri == 2) { blob = r.blob * 2 / geom.px; if (blob < 4) blob = 4; }
    w = blob < geom.w ? blob : geom.w;
    h = blob < geom.h ? blob : geom.h;
    x0 = (geom.w - w) / 2;
    y0 = (geom.h - h) / 2;
  }
  for (int y = y0; y < y0 + h; y++)
    for (int x = x0; x < x0 + w; x++)
      if (trng_q_bits(1)) cur->r[y][x >> 5] |= 1u << (x & 31);
  count = 0;
  done_at = 0;
}

bool rule_frame() {
  if (done_at) { if (!hold_over()) return false; rule_start(*rule); return true; }
  life::step(geom, *cur, *nxt);
  life::Grid* t = cur; cur = nxt; nxt = t;
  if (xmas()) xmas_apply(*cur);
  const uint16_t per128 = xmas() ? 0 : LIFE_FLIP_PER128[settings().sim_flip_idx[rule_index(*rule)]];
  for (flip_acc += per128; flip_acc >= 128; flip_acc -= 128, flips++) {  // as Life's Random flips
    const int x = (int)trng_q_uniform(geom.w), y = (int)trng_q_uniform(geom.h);
    cur->r[y][x >> 5] ^= 1u << (x & 31);
  }
  if (flips) { count++; return true; }  // flipped: no end detection
  uint32_t h = life::id_hash(geom, *cur);
  for (int k = 0; k < HIST && k < (int)count; k++)
    if (hist[k] == h) { done_at = millis() | 1; return true; }
  hist[count % HIST] = h;
  count++;
  return true;
}

void rule_render(GFXcanvas1& c) {
  const int px = geom.px;
  for (int y = 0; y < geom.h; y++)
    for (int x = 0; x < geom.w; x++)
      if (life::cell(*cur, x, y)) c.fillRect(geom.ox + x * px, geom.oy + y * px, px, px, BLACK);
}

// ---------- 3: crystal growth (DLA), 4 px cells, 100 x 75 ----------
// Walkers start at a random point on a circle just outside the crystal and wander until
// they touch it; the screen edge is a wall (a walker stops at it), so none is lost. A walker
// well outside the circle that holds the crystal jumps (distance to the circle - 2) cells
// at once in its random direction: it cannot touch the crystal on the way, and big
// crystals do not slow down. (The circle, not the bounding box: a box hands its corners,
// and so the diagonal arms, most of the walkers.) Branches may reach the top and bottom;
// it ends when the crystal reaches C_END_R from the centre (or at C_END_CELLS cells, or
// when nothing sticks for C_STALL_FRAMES updates; both only safety stops).
constexpr int CW = 100, CH = 75, CX = CW / 2, CY = CH / 2;
constexpr int DLA_STEPS = 1000;
constexpr int C_END_CELLS = 2500, C_STALL_FRAMES = 60;
constexpr float C_END_R = CX - 3;  // 47 cells: nearly to the left and right edges
int16_t wx, wy;
float crad;  // distance from the centre to the farthest crystal cell
int stall = 0;
bool walker = false;

float c_dist(int x, int y) { return sqrtf((float)((x - CX) * (x - CX) + (y - CY) * (y - CY))); }

bool touches(int x, int y) {
  for (int dy = -1; dy <= 1; dy++)
    for (int dx = -1; dx <= 1; dx++) {
      int u = x + dx, v = y + dy;
      if (u >= 0 && v >= 0 && u < CW && v < CH && st[v * CW + u]) return true;
    }
  return false;
}

void dla_spawn() {  // a random on-screen point on the circle crad + 4, not next to the crystal
  float r = crad + 4;
  for (int tries = 0; tries < 64; tries++) {
    float a = trng_q_uniform(3600) * (6.2831853f / 3600);
    wx = (int16_t)lroundf(CX + r * cosf(a));
    wy = (int16_t)lroundf(CY + r * sinf(a));
    if (wx >= 0 && wy >= 0 && wx < CW && wy < CH && !touches(wx, wy)) { walker = true; return; }
  }
}

void dla_start() {
  memset(st, 0, CW * CH);
  st[CY * CW + CX] = 1;
  crad = 0;
  walker = false;
  done_at = 0;
  count = 1;
  stall = 0;
}

bool dla_frame() {
  if (done_at) { if (!hold_over()) return false; dla_start(); return true; }
  static const int8_t DX[4] = {0, 1, 0, -1}, DY[4] = {-1, 0, 1, 0};
  bool grew = false;
  for (int s = 0; s < DLA_STEPS; s++) {
    if (!walker) { dla_spawn(); if (!walker) break; }
    uint8_t d = trng_q_bits(2);
    int len = (int)(c_dist(wx, wy) - crad) - 2;
    if (len < 1) len = 1;
    int nx = wx + DX[d] * len, ny = wy + DY[d] * len;
    wx = nx < 0 ? 0 : nx >= CW ? CW - 1 : nx;
    wy = ny < 0 ? 0 : ny >= CH ? CH - 1 : ny;
    if (!touches(wx, wy)) continue;
    st[wy * CW + wx] = 1;
    walker = false;
    grew = true;
    float r = c_dist(wx, wy);
    if (r > crad) crad = r;
    if (++count >= (uint32_t)C_END_CELLS || crad >= C_END_R) { done_at = millis() | 1; return true; }
  }
  stall = grew ? 0 : stall + 1;
  if (stall >= C_STALL_FRAMES) { done_at = millis() | 1; return true; }
  return grew;
}

void dla_render(GFXcanvas1& c) {
  for (int y = 0; y < CH; y++)
    for (int x = 0; x < CW; x++)
      if (st[y * CW + x]) c.fillRect(x * 4, y * 4, 4, 4, BLACK);
}

// ---------- 4: maze, 4 px units (D099: 2, 4, 8 or 16 px), 99 x 75 units = 49 x 37 maze cells at 4 px ----------
// st: 1 wall, 0 open, 2 reached by the flood, 3 on the solution path. Flood and path are
// both drawn grey: when the goal is reached the flood clears and only the path stays grey
// (T031: a 1 px flood dot was too small to see, and a 2 px black path looked like a wall).
// D099: the grid follows the cell size: units = screen / px, made odd (walls on both edges);
// maze cells = (units - 1) / 2. Steps per update scale with the cell count, so a maze takes
// about as many updates at every size (4 px: 80 carve and 140 flood steps, as before).
int MPX = 4, UW = 99, UH = 75, MW = 49, MH = 37, MOX = 2, MOY = 0;
int CARVE_STEPS = 80, FLOOD_STEPS = 140;
void maze_geometry() {
  const uint8_t v = settings().maze_px;
  MPX = v == 2 || v == 8 || v == 16 ? v : 4;
  UW = 400 / MPX; if (!(UW & 1)) UW--;
  UH = 300 / MPX; if (!(UH & 1)) UH--;
  MW = (UW - 1) / 2; MH = (UH - 1) / 2;
  MOX = (400 - UW * MPX) / 2; MOY = (300 - UH * MPX) / 2;
  const int k = (4 * 4) / (MPX * MPX) ? (4 * 4) / (MPX * MPX) : 0;  // 4x at 2 px, 1x at 4 px
  CARVE_STEPS = k ? 80 * k : (MPX == 8 ? 20 : 5);
  FLOOD_STEPS = k ? 140 * k : (MPX == 8 ? 35 : 9);
}
enum class MazePhase : uint8_t { Carve, Flood, Done };
MazePhase phase;
int sp, qh, qt;
bool full_request = false;  // 0.9.47 (Alec): a full refresh before each new maze clears ghosting

int unit(int mx, int my) { return (2 * my + 1) * UW + 2 * mx + 1; }

void maze_start() {
  maze_geometry();
  memset(st, 1, UW * UH);
  int m = trng_q_uniform(MW * MH);
  st[unit(m % MW, m / MW)] = 0;
  q[0] = m;
  sp = 1;
  phase = MazePhase::Carve;
  done_at = 0;
}

bool maze_frame() {
  static const int8_t DX[4] = {0, 1, 0, -1}, DY[4] = {-1, 0, 1, 0};
  if (phase == MazePhase::Done) {
    if (!hold_over()) return false;
    maze_start();
    full_request = true;
    return true;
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
      uint8_t d = opts[trng_q_uniform(n)];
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
      done_at = millis() | 1;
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
      int16_t X = MOX + x * MPX, Y = MOY + y * MPX;
      if (v == 1) c.fillRect(X, Y, MPX, MPX, BLACK);
      else if (v >= 2)  // flood, and then the solution path: 50% grey
        draw::grey(c, X, Y, MPX, MPX);
    }
}

// ---------- 5: forest fire, 4 px cells, 100 x 75 ----------
// st: 0 empty, 1 tree, 2 burning, 3 firebreak (Firewall setting, 0.9.44: no tree grows
// there and fire never enters it, since only 0 grows and only 1 ignites).
constexpr int FW = 100, FH = 75, GROW_PER_FRAME = 90;
// 0.9.45: lightning strikes every N generations (Forest fire settings, 8 to 256; default 32).
// A generation is one fire_spread step; each panel update runs two.
uint32_t fire_gen = 0;

// Firebreak layout (Alec's sketch 2026-12-18), 2 cells thick, in cells (x, y): a bracket
// open to the right (top and bottom rows x 22-77, left side x 22) and a line from the
// middle out to the right edge (y 37, x 49-99).
struct Bar { uint8_t x0, y0, x1, y1; };  // inclusive
const Bar FIREWALL[] = {{22, 17, 77, 18}, {22, 54, 77, 55}, {22, 17, 23, 55}, {49, 36, 99, 37}};

void fire_walls() {
  for (const Bar& b : FIREWALL)
    for (int y = b.y0; y <= b.y1; y++)
      for (int x = b.x0; x <= b.x1; x++) st[y * FW + x] = 3;
}

void fire_strike() {
  for (int t = 0; t < 30; t++) {  // a few tries to hit a tree
    int i = trng_q_uniform(FW * FH);
    if (st[i] == 1) { st[i] = 2; return; }
  }
}

// Induce loop fire (0.9.50, 0.9.51: Firewall forced on, no lightning after the first strike;
// Alec 2026-12-18): one fire front that runs round the ring of forest the
// firewall makes. Lightning hits the corridor left of the bracket (x 0-21), and a gap of bare
// ground 3 rows deep right under the strike, across the whole corridor, stops the fire going
// down: only the upward front lives. A lap is about 265 cells, ~133 updates at 2 cells per
// update; burnt ground passes the ~59% percolation density again after ~75 to 90 updates
// (90 regrowths per update in 7,500 cells), so the front comes back to fuel and goes round
// again. If the fire ever dies out, a new run starts.
void fire_loop_ignite() {
  const int y = 28 + trng_q_uniform(8);  // rows 28-35: the gap (y+1 to y+3) stays beside the wall (rows 17-55)
  const int x = 2 + trng_q_uniform(18);  // columns 2-19
  for (int gy = y + 1; gy <= y + 3; gy++)
    for (int gx = 0; gx < 22; gx++) st[gy * FW + gx] = 0;
  st[(y - 1) * FW + x] = 1;  // a tree above the strike, so the front gets going
  st[y * FW + x] = 2;
}

void fire_start() {
  for (int i = 0; i < FW * FH; i++) st[i] = trng_q_bits(2) != 0;  // 75% trees: dense enough for big fires
  const Settings& s = settings();
  if (s.fire_firewall || s.fire_loop) fire_walls();
  fire_gen = 0;
  if (s.fire_loop) fire_loop_ignite();
  else fire_strike();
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
  const uint16_t every = fire_lightning_gens(settings().fire_lightning);
  bool strike = false;
  for (int k = 0; k < 2; k++) {
    fire_spread();
    if (++fire_gen % every == 0) strike = true;
  }
  if (settings().fire_loop) {  // Loop fire: if the fire has died out, a new run
    bool burning = false;
    for (int i = 0; i < FW * FH && !burning; i++) burning = st[i] == 2;
    if (!burning) {
      fire_start();
      full_request = true;
      return true;
    }
  }
  for (int k = 0; k < GROW_PER_FRAME; k++) {
    int i = trng_q_uniform(FW * FH);
    if (st[i] == 0) st[i] = 1;
  }
  if (strike && !settings().fire_loop) fire_strike();  // Induce loop fire: only the first strike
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
      else if (v == 3)                            // firebreak: solid 50% grey, no gaps
        draw::grey(c, X, Y, 4, 4);
    }
}

const char* const TITLES[COUNT] = {RULES[0].title, RULES[1].title, RULES[2].title,
                                   "Crystal growth", "Generate maze and solve", "Forest fire", XMAS.title, "Stock ticker"};
const char* const CAPS[COUNT - 3] = {"Crystal growth: random walkers stick",
                                     "Maze: random carve, then flood fill solve", "Forest fire: grow, lightning, burn", "", ""};
// D110 (2026-12-24): every info page in the same order: what happens, Start, how it ends,
// Gear (its settings, no default values, so the text cannot go stale), then the rule code.
const char* const INFO[COUNT] = {
    // Day and Night
    "Each generation, every cell counts its 8 neighbours, and all cells change at once:\n"
    "- a dead (white) cell is born with 3, 6, 7 or 8;\n"
    "- a live (black) cell survives with 3, 4, 6, 7 or 8.\n\n"
    "Black and white follow the same rule: swap every cell and it behaves the same, so black "
    "blobs and white holes both grow and wander.\n\n"
    "Start: each cell is one bit from the hardware TRNG.\n\n"
    "Ends when the grid repeats (still or blinking): held 6 s, then a new run. Often it keeps "
    "changing for ever. With random flips it never ends.\n\n"
    "Gear: cell size (2 to 16 px), whether the edges loop round, random flips, standby time.\n\n"
    "Rule code: B3678/S34678 (B: born with, S: survives with).",
    // Seeds
    "Each generation, every cell counts its 8 neighbours, and all cells change at once:\n"
    "- a dead cell is born with exactly 2;\n"
    "- every live cell dies: none survives.\n\n"
    "Even so it explodes: sparks keep breeding and spread over the whole screen.\n\n"
    "Start: an 8 x 8 patch in the middle, one hardware TRNG bit per cell.\n\n"
    "Ends when the grid repeats or dies out: held 6 s, then a new run. With random flips it "
    "never ends.\n\n"
    "Gear: cell size (2 to 16 px), whether the edges loop round, random flips, standby time.\n\n"
    "Rule code: B2/S (B: born with, S: survives with; nothing after S: none survive).",
    // Maze rule
    "Each generation, every cell counts its 8 neighbours, and all cells change at once:\n"
    "- a dead cell is born with exactly 3;\n"
    "- a live cell survives with 1 to 5.\n\n"
    "It grows outwards as thin walls with corridors between them, like a maze.\n\n"
    "Start: a patch in the middle, one hardware TRNG bit per cell (24 cells across at 2 px, "
    "12 at 4 px, 6 at 8 px, 4 at 16 px, so big cells leave room to grow).\n\n"
    "Ends when the grid stops changing: held 6 s, then a new run. With random flips it never "
    "ends.\n\n"
    "Gear: cell size (2 to 16 px), whether the edges loop round, random flips, standby time.\n\n"
    "Rule code: B3/S12345 (B: born with, S: survives with).",
    // Crystal growth
    "Diffusion-limited aggregation on 4 px cells. A walker appears on a circle just outside "
    "the crystal and steps up, down, left or right at random. When it touches the crystal, it "
    "sticks, and a new walker starts.\n\n"
    "Branch tips catch walkers before they reach the gaps, so it grows branching arms, like "
    "frost. (Far out, a walker takes one long step to save time.)\n\n"
    "Start: one cell in the middle; every walker start and step comes from the hardware TRNG.\n\n"
    "Ends near the left and right edges: held 6 s, then a new one.\n\n"
    "Gear: standby time.",
    // Maze: make and solve
    "Make: a random depth-first search. From a random cell, knock down the wall to a random "
    "unvisited neighbour and move there; when stuck, back up. Then there is exactly one path "
    "between any two cells.\n\n"
    "Solve: a flood (grey) spreads from the top left, nearest cells first (breadth-first), "
    "until it reaches the bottom right. Then only the path stays grey.\n\n"
    "Start: the first cell and every turn are picked by the hardware TRNG.\n\n"
    "Ends when solved: held 6 s, then a new maze.\n\n"
    "Gear: cell size (2 to 16 px; 49 x 37 maze cells at 4 px), standby time.",
    // Forest fire
    "4 px cells: squares are trees, X is fire. Each update:\n"
    "- two generations: fire spreads to the neighbouring trees (up, down, left, right) "
    "and a burning cell burns out and leaves empty ground;\n"
    "- 90 random places grow a tree if empty;\n"
    "- every N generations, lightning hits a random tree.\n\n"
    "Start: each cell is a tree with chance 3 in 4. Every place and chance comes from the "
    "hardware TRNG.\n\n"
    "It never ends.\n\n"
    "Gear: Induce loop fire, Firewall, Lightning (every 8 to 256 generations), standby time.\n"
    "- Firewall: grey firebreak lines where no tree grows, so fire cannot cross them.\n"
    "- Induce loop fire: the walls are on and lightning strikes once, left of the walls, with "
    "bare ground cleared under it, so a single fire front runs round the walls. A lap takes "
    "longer than the forest takes to grow back, so the fire can go round for ever. If it dies "
    "out, a new run starts.",
    // Merry Christmas
    "Merry Christmas, Kevin!\n\n"
    "Maze rule (B3/S12345) on 4 px cells, around a black block that never changes: the "
    "letters are white corridors one cell wide. The block's cells still count as "
    "neighbours, so the maze grows out from it.\n\n"
    "Start: a band two cells wide round the block, one hardware TRNG bit per cell. When "
    "the screen stops changing it is held 6 s, then a new maze grows.",
    // Stock ticker
    "A random walk drawn like a stock chart. Each generation one hardware TRNG bit picks up "
    "or down, so it is a fair coin flip, not a price model.\n\n"
    "The newest point is at the right edge, with an arrow along the last move (none with "
    "candlesticks); older ones slide left and drop off. There are no axes: the height always "
    "fits the lowest and highest point on screen.\n\n"
    "Start: a flat line.\n\n"
    "It never ends.\n\n"
    "Gear: speed (every update up to one a minute), history length (16 to 512 generations), "
    "multiplier (each move in a row the same way is that many times bigger than the one "
    "before, 1.5x: 1, 1.5, 2.25, ..., so runs turn into rallies and crashes), candlesticks "
    "(every 4, 8 or 16 generations as one bar, hollow up, filled down), moving average (a "
    "grey line, the mean of the last 8 to 64 values), standby time.",
};
}  // namespace

const char* title(uint8_t i) { return i < COUNT ? TITLES[i] : ""; }
const char* caption(uint8_t i) { return i < 3 ? RULES[i].cap : i < COUNT ? CAPS[i - 3] : ""; }
const char* info(uint8_t i) { return i < COUNT ? INFO[i] : ""; }

bool take_full_request() { bool r = full_request; full_request = false; return r; }

uint32_t settled_ms() { return done_at ? millis() - done_at : 0; }

bool has_settings(uint8_t i) { return i < COUNT; }  // D066: every simulation has its own settings page

void start(uint8_t i) {
  switch (i) {
    case 0: case 1: case 2: rule_start(RULES[i]); break;
    case 3: dla_start(); break;
    case 4: maze_start(); break;
    case 5: fire_start(); break;
    case 6: rule_start(XMAS); break;
    case 7: ticker_start(); break;
  }
}

bool frame(uint8_t i) {
  switch (i) {
    case 0: case 1: case 2: return rule_frame();
    case 3: return dla_frame();
    case 4: return maze_frame();
    case 5: return fire_frame();
    case 6: return rule_frame();
    case 7: return ticker_frame();
  }
  return false;
}

void meta(uint8_t i, char* out, size_t n) {
  char v[16];
  switch (i) {
    case 0: case 1: case 2: case 6: case 7: draw::with_commas(v, sizeof v, count); snprintf(out, n, "gen %s", v); return;
    case 3: draw::with_commas(v, sizeof v, count); snprintf(out, n, "%s cells", v); return;
    case 4: snprintf(out, n, "%s", phase == MazePhase::Carve ? "carving" : phase == MazePhase::Flood ? "solving" : "solved"); return;
    case 5: draw::with_commas(v, sizeof v, fire_gen); snprintf(out, n, "gen %s", v); return;
  }
  if (n) out[0] = 0;
}

void render(uint8_t i, GFXcanvas1& c) {
  switch (i) {
    case 0: case 1: case 2: rule_render(c); break;
    case 3: dla_render(c); break;
    case 4: maze_render(c); break;
    case 5: fire_render(c); break;
    case 6: rule_render(c); break;
    case 7: ticker_render(c); break;
  }
}
}  // namespace anim
