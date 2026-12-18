#include "unlock.h"
#include <string.h>
#include <stdio.h>
#include "settings.h"

namespace unlock {
namespace {
// SHA-256 of "rng_box unlock code " + the 6 digits. Only the hashes are in the firmware.
// (Honest note for the reader: six digits are a million guesses, so a hash only keeps the
// codes from being read straight off the flash; it is not a lock against a determined
// owner, and is not meant to be. It is a game.)
const uint8_t HASHES[CODES][32] = {
    {0xCD, 0x96, 0x0C, 0xC2, 0xF6, 0xE9, 0x2E, 0xE1, 0x7C, 0x09, 0xFB, 0xBA, 0x71, 0xF9, 0x6B, 0x58, 0x76, 0x42, 0x1E, 0x3F, 0x47, 0xAB, 0x90, 0x0F, 0x29, 0xCF, 0xE7, 0x4B, 0xE9, 0xDC, 0x4C, 0x8D},
    {0x4C, 0x87, 0xC0, 0x45, 0xDD, 0x9A, 0xE1, 0x29, 0xE4, 0x6B, 0x53, 0xD1, 0x54, 0x01, 0x22, 0xAD, 0x25, 0x4E, 0x25, 0xF6, 0x75, 0xAE, 0xF5, 0xCE, 0xCC, 0x45, 0x20, 0x0E, 0x07, 0x91, 0x28, 0xEA},
    {0xFC, 0xD8, 0x19, 0xA6, 0xA7, 0xB0, 0x60, 0xD6, 0x16, 0xE6, 0xBC, 0x78, 0xC2, 0xC2, 0x55, 0xCB, 0x53, 0x0F, 0x65, 0x30, 0x8B, 0x67, 0xE9, 0x57, 0x30, 0xAC, 0x79, 0x40, 0x10, 0xFC, 0x7C, 0x11},
};
const char* const SALT = "rng_box unlock code ";

// ---- SHA-256 (FIPS 180-4), small and plain; only hashes a few bytes on a code entry ----
const uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

inline uint32_t ror(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

void sha256_block(uint32_t h[8], const uint8_t* p) {
  uint32_t w[64];
  for (int i = 0; i < 16; i++) w[i] = (uint32_t)p[4 * i] << 24 | p[4 * i + 1] << 16 | p[4 * i + 2] << 8 | p[4 * i + 3];
  for (int i = 16; i < 64; i++) {
    uint32_t s0 = ror(w[i - 15], 7) ^ ror(w[i - 15], 18) ^ (w[i - 15] >> 3);
    uint32_t s1 = ror(w[i - 2], 17) ^ ror(w[i - 2], 19) ^ (w[i - 2] >> 10);
    w[i] = w[i - 16] + s0 + w[i - 7] + s1;
  }
  uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], k = h[7];
  for (int i = 0; i < 64; i++) {
    uint32_t t1 = k + (ror(e, 6) ^ ror(e, 11) ^ ror(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
    uint32_t t2 = (ror(a, 2) ^ ror(a, 13) ^ ror(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
    k = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
  }
  h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += k;
}

// Messages here are under 56 bytes: one padded block.
void sha256(const char* msg, uint8_t out[32]) {
  uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  uint8_t blk[64] = {0};
  size_t n = strlen(msg);
  memcpy(blk, msg, n);
  blk[n] = 0x80;
  uint64_t bits = (uint64_t)n * 8;
  for (int i = 0; i < 8; i++) blk[63 - i] = (uint8_t)(bits >> (8 * i));
  sha256_block(h, blk);
  for (int i = 0; i < 8; i++)
    for (int j = 0; j < 4; j++) out[4 * i + j] = (uint8_t)(h[i] >> (24 - 8 * j));
}

uint8_t code_level(uint8_t mask, uint8_t i) { return (mask >> (2 * i)) & 3; }

uint8_t feature_level(Feature f) {
  if (f <= Feature::Seeds) return 1;
  if (f <= Feature::OneInN) return 2;
  return 3;
}
}  // namespace

uint8_t level() {
  uint8_t n = 0, m = settings().unlocked_mask;
  for (uint8_t i = 0; i < CODES; i++) if (code_level(m, i)) n++;
  return n;
}

uint8_t access_level() {
  uint8_t l = level();
  if (l < CODES) return 4 - l;
  return settings().developer ? 0 : 1;
}

bool has(Feature f) { return level() >= feature_level(f); }

Result try_code(uint32_t code, uint8_t* lvl) {
  char msg[40];
  snprintf(msg, sizeof msg, "%s%06lu", SALT, (unsigned long)code);
  uint8_t h[32];
  sha256(msg, h);
  for (uint8_t i = 0; i < CODES; i++) {
    if (memcmp(h, HASHES[i], 32) != 0) continue;
    Settings& s = settings();
    uint8_t was = code_level(s.unlocked_mask, i);
    if (was) { *lvl = was; return Result::AlreadyUsed; }
    uint8_t next = level() + 1;
    s.unlocked_mask |= next << (2 * i);
    if (next >= CODES) s.developer = 1;  // the last code unlocks developer mode too (D035)
    settings_save();
    *lvl = next;
    return Result::Unlocked;
  }
  return Result::Invalid;
}

const char* level_items(uint8_t lvl) {
  switch (lvl) {
    case 1: return "The Simulations menu, with:\n- Game of Life\n- Maze rule\n- Seeds";
    case 2: return "Two more Random Number Generators:\n- Pick a card\n- 1 in N";
    case 3: return "The rest of the Simulations:\n- Crystal growth\n- Day and Night\n- Forest fire\n"
                   "- Generate maze and solve\nAnd Settings > Developer mode";
    default: return "";
  }
}

void relock() {
  Settings& s = settings();
  s.unlocked_mask = 0;
  s.developer = 0;
  // Nothing may point at a locked page.
  if (s.default_action != DefaultAction::Coin && s.default_action != DefaultAction::Dice)
    s.default_action = DefaultAction::Coin;
  settings_save();
}

uint8_t all_unlocked_mask() { return 1 | 2 << 2 | 3 << 4; }
}  // namespace unlock
