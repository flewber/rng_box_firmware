// Locked demo mode and unlock codes (T018, D035). The box ships at level 0; each of the
// three codes (given with later presents) raises it by one, in a fixed order, whichever
// code it is. Each code works once; entering a used one says what it unlocked. Level 3 =
// everything, developer mode included. State: Settings::unlocked_mask (2 bits per code:
// the level that code unlocked, 0 = unused), written only when a code is entered.
#pragma once
#include <stdint.h>

namespace unlock {
constexpr uint8_t CODES = 3;
constexpr uint8_t MAX_INPUTS = 16;  // the code page takes up to this many inputs (codes are 6, D038)

enum class Feature : uint8_t {
  // Level 1
  Simulations, Life, MazeRule, Seeds,
  // Level 2
  Card, OneInN,
  // Level 3 (everything else)
  CrystalGrowth, DayNight, ForestFire, MazeSolve, Developer,
};

uint8_t level();  // codes used, 0..3
inline bool full() { return level() >= CODES; }
// User access level (D035, D037): 0 developer, 1 fully unlocked, 2 one code left, 3 two
// codes left, 4 locked demo mode (three codes left). Shown in Settings > About.
uint8_t access_level();
bool has(Feature f);

enum class Result : uint8_t { Invalid, Unlocked, AlreadyUsed };
// Check a code. Unlocked: the next level is set (and saved), *lvl = that level.
// AlreadyUsed: *lvl = the level this code unlocked before.
// code: the inputs as letters, R (dial CW), L (dial CCW), A (Action), e.g. "RRLARL".
Result try_code(const char* code, uint8_t* lvl);
// What a level unlocks, as lines for a text page ("- Game of Life\n...").
const char* level_items(uint8_t lvl);

void relock();      // developer: back to locked demo mode (level 0, developer mode off)
uint8_t all_unlocked_mask();  // the mask for a fully unlocked box (settings migration)
}  // namespace unlock
