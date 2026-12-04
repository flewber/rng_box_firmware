// RNG box bench demo: Conway's Game of Life, running continuously on USB power.
// Not the real mode (that is T009, which adds seeds, settings and the power latch).
// Grid per T009: 100 x 75 cells of 4 px, wrapping at the edges, seeded from the TRNG.
// One partial refresh per generation. Full refresh only when a new seed starts (Alec
// prefers no flashing during an animation; see the planning repo's
// context/epaper-refresh.md for the manufacturer guidance). A new seed when the pattern dies or repeats (ring of 30 hashes).
#include <SPI.h>
#include <GxEPD2_BW.h>
#include <trng.h>  // direct TRNG driver, D018

constexpr int PIN_CS = 17, PIN_DC = 20, PIN_RST = 21, PIN_BUSY = 22;
constexpr int PIN_SCK = 18, PIN_MOSI = 19;
constexpr int GW = 100, GH = 75, CELL = 4, RING = 30;

GxEPD2_BW<GxEPD2_420_GDEY042T81, GxEPD2_420_GDEY042T81::HEIGHT>
  display(GxEPD2_420_GDEY042T81(PIN_CS, PIN_DC, PIN_RST, PIN_BUSY));

uint8_t grid[GH][GW], next_[GH][GW];
uint32_t hashes[RING], gen = 0, seedNo = 0;

void seed() {
  for (int y = 0; y < GH; y++)
    for (int x = 0; x < GW; x++) grid[y][x] = trng_uniform(100) < 30;  // 30% alive, unbiased (D018)
  memset(hashes, 0, sizeof hashes);
  gen = 0; seedNo++;
}

uint32_t step() {  // returns a hash of the new grid; 0 if everything died
  uint32_t h = 2166136261u, alive = 0;
  for (int y = 0; y < GH; y++)
    for (int x = 0; x < GW; x++) {
      int n = 0;
      for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++)
          if (dx || dy) n += grid[(y + dy + GH) % GH][(x + dx + GW) % GW];
      uint8_t v = n == 3 || (n == 2 && grid[y][x]);
      next_[y][x] = v; alive += v;
      h = (h ^ (v + x * 131 + y * 7919 * v)) * 16777619u;
    }
  memcpy(grid, next_, sizeof grid);
  gen++;
  return alive ? h : 0;
}

void draw(bool full) {
  if (full) display.setFullWindow(); else display.setPartialWindow(0, 0, display.width(), display.height());
  display.firstPage();
  do {
    display.fillScreen(GxEPD_WHITE);
    for (int y = 0; y < GH; y++)
      for (int x = 0; x < GW; x++)
        if (grid[y][x]) display.fillRect(x * CELL, y * CELL, CELL - 1, CELL - 1, GxEPD_BLACK);
  } while (display.nextPage());
  display.powerOff();  // supply off right after each update: avoids the grey border (T016)
}

void setup() {
  Serial.begin(115200);
  SPI.setSCK(PIN_SCK); SPI.setTX(PIN_MOSI);
  display.init(0, true, 2, false);
  display.epd2.selectFastFullUpdate(true);  // normal full (0xF7) hangs on this panel (T001)
  display.setRotation(2);
  seed();
  draw(true);
}

void loop() {
  uint32_t h = step();
  bool repeat = false;
  for (int i = 0; i < RING; i++) repeat |= h && hashes[i] == h;
  hashes[gen % RING] = h;
  uint32_t t = millis();
  draw(false);
  Serial.printf("seed %lu gen %lu: %lu ms\n", (unsigned long)seedNo, (unsigned long)gen, millis() - t);
  if (h == 0 || repeat) {
    Serial.printf("seed %lu %s at gen %lu, reseeding\n", (unsigned long)seedNo, h ? "repeats" : "died", (unsigned long)gen);
    delay(3000);
    seed();
    draw(true);
  }
}
