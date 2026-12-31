// Persistent settings in one 4 KB flash sector (the arduino-pico EEPROM sector at the end
// of flash). Written only when the bytes change (ui-spec 7.4, AGENTS.md), never on a
// minute wake. Layout: magic, version, size, payload, CRC-32 over everything before it.
// A blank sector, unknown version or bad CRC loads the defaults.
// Note: Life save slots (D019, up to 15 KB each) do not fit here; T009 needs its own
// flash area.
#pragma once
#include <Arduino.h>

enum class DefaultAction : uint8_t {  // Action button default action (ui-spec section 5, D026)
  // Values are stored: never renumber. 0.9.9 merged the coins and the dice (D030); the
  // retired values are mapped to Coin and Dice when settings load.
  Coin, BinaryCoinRetired, Dice, TwoDiceRetired, Card, OneInN, LifeNewSeed, LifeLoadSlot,
  Sim,  // 0.9.70 (D058): start one of the animations; action_slot = its anim.h index
  COUNT
};
// Coin faces (Coin flip page gear, Alec 2026-12-14). Stored values; the menu order is
// Text, Binary, Linked list, Terminal.
enum CoinStyle : uint8_t { COIN_LIST = 0, COIN_TEXT = 1, COIN_BINARY = 2, COIN_TERMINAL = 3, COIN_STYLE_COUNT };
enum class StandbyStyle : uint8_t { Static, Clock, COUNT };  // D006

// Bump SETTINGS_VERSION whenever this struct changes, and add a migration in
// settings.cpp so a firmware update keeps the user's settings.
constexpr uint16_t SETTINGS_VERSION = 3;  // 2 (0.9.16): AM/PM layout appended; v1 loads as is
// 3 (0.9.34): developer byte. Settings from version 1 or 2 come from Alec's own bench box:
// they load fully unlocked with developer mode on (D035). A blank box starts locked.

struct Settings {
  // General (D006)
  DefaultAction default_action;
  uint8_t action_slot;           // 0..15, for DefaultAction::LifeLoadSlot; anim index for DefaultAction::Sim
  StandbyStyle standby;
  uint8_t flip_anim;          // card flip animation (T008); 0.9.85 (D085): the card's only, set in Pick a card settings
  uint32_t one_in_n;          // 1..999,999,999, default 100 (T008)
  // Clock (D007, T010)
  int16_t utc_offset_min;     // default US Central (D027)
  uint8_t us_dst;
  uint8_t clock_24h;
  uint8_t clock_display;      // T010: normal, Y2038, one big + other small
  // Life (D016, D017, T009)
  uint8_t life_cell_px;       // 1, 2, 4, 8, 16; default 4
  uint8_t life_timeout_idx;   // index into LIFE_TIMEOUT_MIN; default 8 min
  uint8_t life_regen_on_loop;
  uint8_t life_always_count;
  uint8_t life_end_stats;
  // Unlocks (T018, D035): 2 bits per code (unlock.h): the level it unlocked, 0 = unused
  uint8_t unlocked_mask;
  // Life, 0.6.0: taken from reserved, so 0 must mean the old behaviour (no version bump)
  uint8_t life_dead_edges;    // 0 = borders loop round (torus, default); 1 = cells past the edge are dead
  uint8_t life_flip_idx;      // index into LIFE_FLIP_PER128 (D098); 0 = off
  uint8_t dial_reversed;      // 0.6.1: 1 = swap the dial's turn direction (0 = as measured)
  uint8_t action_always;      // 0.8.0 (D026): 0 = mode dependent (default), 1 = always the default action
  uint8_t coin_style;         // 0.9.8: CoinStyle; 0 = linked list (the default)
  uint8_t dice_count;         // 0.9.9: 1..6 dice on Roll dice, default 2 (0 in older settings = 2)
  // Clock digit layout (Clock settings > Digit layout, 0.9.12). clock_layout_set 0 = the
  // built-in defaults (180, 70, 25, 20, 30: Alec's tuning, 0.9.14); 1 = the five values below.
  uint8_t clock_layout_set, clock_h, clock_w, clock_gap, clock_cgap, clock_edge;
  // 0.9.56 (D046), taken from reserved: tz_label: TzLabel, 0 = UTC. tz_zone: unused since
  // 0.9.61 (D050, the zone is the utc_offset_min / us_dst pair); kept zero.
  uint8_t tz_zone, tz_label;
  uint8_t reserved[2];       // room to grow without a version bump (must stay zero)
  // Version 2 (0.9.16): AM / PM mark on the clock (Digit layout editor). ampm_set 0 = the
  // built-in defaults. x, y: from the last digit's bottom-right corner to the letters'
  // top-left (px, may be negative); w, h: each letter's box; sp: gap between the letters.
  uint8_t ampm_set, ampm_h, ampm_w;
  int8_t ampm_x, ampm_y;
  uint8_t ampm_sp;
  // 0.9.17: digit layout for the 24 h clock (the clock_* bytes above are the 12 h one).
  // clock24_set 0 = the built-in 24 h defaults.
  uint8_t clock24_set, clock24_h, clock24_w, clock24_gap, clock24_cgap, clock24_edge;
  uint8_t ampm_mw;            // 0.9.18: width of the M (0 = same as ampm_w)
  uint8_t clock_battery;      // 0.9.23: 1 = battery icon on the clock face (Clock settings > Show battery); 0 = no
  uint8_t developer;          // 0.9.34 (D031, D035): 1 = developer mode on
  uint8_t fire_firewall;      // 0.9.44: Forest fire settings > Firewall; 1 = on, 0 = off (default)
  int8_t fire_lightning;      // 0.9.45: Forest fire lightning every FIRE_LIGHTNING_BASE << n generations,
                              // n -2..3 (8 to 256); 0 = 32 (default; older settings read 0)
  uint8_t fire_loop;          // 0.9.50/0.9.51: Forest fire settings > Induce loop fire; 1 = true (forces Firewall
                              // on and Lightning off, only the first strike), 0 = false
  uint8_t standby_after;      // 0.9.55 (D045): Settings > Standby after, code into STANDBY_AFTER_MIN
                              // via standby_after_min(); 0 = 2 min (default; older settings read 0)
  uint8_t standby_full;       // 0.9.63 (D052): Settings > Standby full refresh, index into
                              // STANDBY_FULL_MIN; 0 = 10 min (default; older settings read 0)
  uint8_t welcome_seen;       // 0.9.65 (D054): 1 = the first-use controls page was closed; 0 = show the
                              // splash and controls page on the first input while locked (default)
  // 0.9.70 (D061): Coin flip settings page. 0 = default for each.
  uint8_t coin_count_off;     // 1 = hide the flip count (0: shown)
  uint8_t coin_history;       // 1 = show the flip history line
  uint8_t coin_keep;          // 1 = keep the history and count through standby and power-off
  uint8_t coin_hist_len;      // kept history: number of flips, 0..64
  uint32_t coin_hist_lo, coin_hist_hi;  // kept history, bit i = flip i back (1 = heads)
  uint32_t coin_count;        // kept flip count
  // 0.9.71 (D066): each simulation's own settings, by anim.h index (Game of Life keeps its
  // life_* settings). 0 = default for each.
  uint8_t sim_timeout[6];     // Standby after: index into LIFE_TIMEOUT_MIN is (code + 3) % 9; 0 = 8 min
  uint8_t sim_cell_px[3];     // rule simulations (Day and Night, Seeds, Maze rule): 2, 4, 8, 16; 0 = its default
  uint8_t sim_dead_edges[3];  // 1 = cells past the edge are dead (0: borders loop round)
  uint8_t sim_flip_idx[3];    // index into LIFE_FLIP_PER128 (D098); 0 = off
  uint8_t sim_timeout_xmas;   // 0.9.74 (D071): Standby after for Merry Christmas (anim 6), coded as sim_timeout
  // 0.9.76 (D074): Stock ticker (anim 7). 0 = default for each.
  uint8_t ticker_speed;       // index into TICKER_STEP_MS; 0 = as fast as the panel goes
  uint8_t ticker_len;         // code into TICKER_LEN: index (code + 3) % 6; 0 = 128 generations (D078)
  uint8_t sim_timeout_ticker; // Standby after, coded as sim_timeout
  uint8_t ticker_mult;        // 0.9.77 (D075): index into TICKER_MULT; 0 = off (every move is 1 step)
  uint8_t ticker_candles;     // 0.9.78 (D076): index into TICKER_CANDLE; 0 = a line
  uint8_t ticker_ma;          // 0.9.78 (D076): index into TICKER_MA; 0 = no moving average
  uint8_t card_deck;          // 0.9.84 (D084): Pick a card fresh deck: 0 = every draw, 1 = on stick click
  uint8_t coin_anim_off;      // 0.9.85 (D085): 1 = no coin flip animation (0: animated, the default)
  uint8_t card_count_off;     // 0.9.86 (D086): 1 = hide the draw count on Pick a card (0: shown)
  uint8_t card_history;       // 0.9.86 (D086): 1 = show the card history beside the card
  uint8_t maze_px;            // 0.9.98 (D099): Generate maze and solve cell size 2, 4, 8, 16; 0 = 4
  int8_t bat_empty_code;      // 0.9.101 (D104, D105): Battery empty below 3300 + 10 x code mV VSYS (0..90); 0 = 3.30 V
  int8_t bat_warn_code;       // 0.9.101 (D104, D105): low battery warning below 3550 + 10 x code mV VSYS (-25..65); 0 = 3.55 V
  // 0.9.103 (D106): settings pages for 1 in N and Roll dice. 0 = default for each.
  uint8_t oneinn_count_on;    // 1 = show the draw count on 1 in N (default false)
  uint8_t dice_total_off;     // 1 = hide the dice total (default: shown)
  uint8_t dice_count_on;      // 1 = show the roll count (default false)
  uint8_t settle_code;        // 1.0.3 (Q56): developer, Wait before power off, code into SETTLE_MS via
                              // settle_idx(); 0 = 1 s (default; older settings read 0)
};

// Standby after (D045): minutes of no input before standby, except where a mode sets its
// own (simulations: Life timeout; battery test: never). Menu order 1, 2, 4, 8, 16, 32; the
// stored code is shifted so 0 means 2 min.
constexpr uint8_t STANDBY_AFTER_MIN[] = {1, 2, 4, 8, 16, 32};  // D046
constexpr uint8_t STANDBY_AFTER_COUNT = sizeof STANDBY_AFTER_MIN;
inline uint8_t standby_after_min(uint8_t code) { return STANDBY_AFTER_MIN[(code + 1) % STANDBY_AFTER_COUNT]; }

// Standby full refresh (D052): the standby clock gets a full refresh when the local minute
// is a multiple of this, so every choice lands on the hour; the minutes between are
// partial. All divide 60.
constexpr uint8_t STANDBY_FULL_MIN[] = {10, 15, 20, 30, 60};
constexpr uint8_t STANDBY_FULL_COUNT = sizeof STANDBY_FULL_MIN;
inline uint8_t standby_full_min(uint8_t i) { return STANDBY_FULL_MIN[i < STANDBY_FULL_COUNT ? i : 0]; }

// Wait before power off (Q56, developer setting): time from the last panel update to the power cut.
// A cut right after a refresh greys the panel a little each time (2 to 13% over 20 cycles); with
// 0.5 s or more it stays white (panel_cycle_test, 2026-12-31). Each second costs about 1 s at
// ~19 mA per clock minute. The stored code is shifted so 0 means 1 s.
constexpr uint16_t SETTLE_MS[] = {0, 500, 1000, 1500, 2000, 4000};
constexpr const char* SETTLE_NAMES[] = {"0 s", "0.5 s", "1 s", "1.5 s", "2 s", "4 s"};
constexpr uint8_t SETTLE_COUNT = sizeof SETTLE_MS / sizeof SETTLE_MS[0];
static_assert(sizeof SETTLE_NAMES / sizeof SETTLE_NAMES[0] == SETTLE_COUNT, "");
inline uint8_t settle_idx(uint8_t code) { return (code + 2) % SETTLE_COUNT; }
inline uint8_t settle_code_of(uint8_t idx) { return (idx + SETTLE_COUNT - 2) % SETTLE_COUNT; }

constexpr uint16_t FIRE_LIGHTNING_BASE = 32;
constexpr int8_t FIRE_LIGHTNING_MIN = -2, FIRE_LIGHTNING_MAX = 3;  // 8 .. 256 generations
inline uint16_t fire_lightning_gens(int8_t n) {
  return n >= 0 ? FIRE_LIGHTNING_BASE << n : FIRE_LIGHTNING_BASE >> -n;
}

constexpr uint16_t LIFE_TIMEOUT_MIN[] = {1, 2, 4, 8, 16, 32, 60, 120, 240};  // D017
// Random cell flips (D098, powers of 2), in flips per 128 generations: off, 1 per 128 gens,
// 1/64, 1/32, 1/16, 1/8, 1/4, 1/2, 1 per gen, 2, 4, 8, 16 per gen.
constexpr uint16_t LIFE_FLIP_PER128[] = {0, 1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 1024, 2048};
constexpr const char* LIFE_FLIP_NAMES[] = {"off", "1 per 128 gens", "1 per 64 gens", "1 per 32 gens",
                                           "1 per 16 gens", "1 per 8 gens", "1 per 4 gens", "1 per 2 gens",
                                           "1 per gen", "2 per gen", "4 per gen", "8 per gen", "16 per gen"};
constexpr uint8_t LIFE_TIMEOUT_COUNT = sizeof LIFE_TIMEOUT_MIN / sizeof LIFE_TIMEOUT_MIN[0];
// D074 Stock ticker: time between generations (0 = every panel update), history lengths.
constexpr uint32_t TICKER_STEP_MS[] = {0, 1000, 2000, 5000, 10000, 30000, 60000};
constexpr uint8_t TICKER_SPEED_COUNT = sizeof TICKER_STEP_MS / sizeof TICKER_STEP_MS[0];
// D078: powers of 2. Stored shifted so 0 = 128 (index 3).
constexpr uint16_t TICKER_LEN[] = {16, 32, 64, 128, 256, 512};
constexpr uint8_t TICKER_LEN_COUNT = sizeof TICKER_LEN / sizeof TICKER_LEN[0];
inline uint8_t ticker_len_idx(uint8_t code) { return (code + 3) % TICKER_LEN_COUNT; }
inline uint8_t ticker_len_code(uint8_t idx) { return (idx + TICKER_LEN_COUNT - 3) % TICKER_LEN_COUNT; }
// D075: momentum multiplier. The n-th move in a row in the same direction is MULT^(n-1) steps.
constexpr float TICKER_MULT[] = {1.0f, 1.1f, 1.25f, 1.5f, 2.0f};
constexpr const char* TICKER_MULT_NAMES[] = {"off", "1.1x", "1.25x", "1.5x", "2x"};
constexpr uint8_t TICKER_MULT_COUNT = sizeof TICKER_MULT / sizeof TICKER_MULT[0];
// D076: candlesticks (generations per candle; 0 = draw a line) and a moving average (gens; 0 = off).
constexpr uint8_t TICKER_CANDLE[] = {0, 4, 8, 16};  // D078: powers of 2
constexpr uint8_t TICKER_CANDLE_COUNT = sizeof TICKER_CANDLE;
constexpr uint8_t TICKER_MA[] = {0, 8, 16, 32, 64};  // D078: powers of 2
constexpr uint8_t TICKER_MA_COUNT = sizeof TICKER_MA;
// D104: battery thresholds on VSYS, in 0.01 V steps (Battery test > settings).
// D105: both 3.30 to 4.20 V, set digit by digit as 1 in N.
constexpr int8_t BAT_EMPTY_MIN = 0, BAT_EMPTY_MAX = 90;    // 3.30 to 4.20 V
constexpr int8_t BAT_WARN_MIN = -25, BAT_WARN_MAX = 65;    // 3.30 to 4.20 V
inline uint16_t bat_empty_mv(int8_t code) { return (uint16_t)(3300 + 10 * code); }
inline uint16_t bat_warn_mv(int8_t code) { return (uint16_t)(3550 + 10 * code); }
constexpr uint8_t LIFE_FLIP_COUNT = sizeof LIFE_FLIP_PER128 / sizeof LIFE_FLIP_PER128[0];
static_assert(sizeof LIFE_FLIP_NAMES / sizeof LIFE_FLIP_NAMES[0] == LIFE_FLIP_COUNT, "");
// D066: a simulation's Standby after, stored shifted so 0 = 8 min (index 3).
inline uint8_t sim_timeout_idx(uint8_t code) { return (code + 3) % LIFE_TIMEOUT_COUNT; }
inline uint8_t sim_timeout_code(uint8_t idx) { return (idx + LIFE_TIMEOUT_COUNT - 3) % LIFE_TIMEOUT_COUNT; }

Settings& settings();        // live copy; edit it, then call settings_save()
inline uint32_t standby_after_ms() { return standby_after_min(settings().standby_after) * 60000UL; }
void settings_load();
bool settings_save();        // writes flash only if the stored bytes differ
void settings_defaults(Settings& s);
void restore_defaults();     // D100: defaults, keeping unlocks, dial, time zone, clock layouts
