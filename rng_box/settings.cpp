#include "settings.h"
#include "tz.h"
#include <EEPROM.h>
#include "unlock.h"

namespace {
constexpr uint32_t MAGIC = 0x52424F58;  // "RBOX"
constexpr size_t SECTOR = 4096;

struct Blob {
  uint32_t magic;
  uint16_t version;
  uint16_t size;
  Settings s;
  uint32_t crc;
};
static_assert(sizeof(Blob) <= SECTOR, "settings must fit one flash sector");

Settings live;

uint32_t crc32(const uint8_t* p, size_t n) {  // CRC-32 (IEEE 802.3), bitwise
  uint32_t c = 0xFFFFFFFF;
  while (n--) {
    c ^= *p++;
    for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320 & (0 - (c & 1)));
  }
  return ~c;
}

void fill(Blob& b, const Settings& s) {
  memset(&b, 0, sizeof b);  // padding bytes must be deterministic for the CRC
  b.magic = MAGIC;
  b.version = SETTINGS_VERSION;
  b.size = sizeof(Settings);
  memcpy(&b.s, &s, sizeof s);
  b.crc = crc32((const uint8_t*)&b, offsetof(Blob, crc));
}

// Clamp anything out of range (a corrupt-but-valid-CRC value, or a future migration bug)
// back to defaults, field by field.
void sanitize(Settings& s) {
  Settings d;
  settings_defaults(d);
  if (s.default_action >= DefaultAction::COUNT) s.default_action = d.default_action;
  if (s.action_slot > 15) s.action_slot = d.action_slot;
  if (s.standby >= StandbyStyle::COUNT) s.standby = d.standby;
  if (s.one_in_n < 1 || s.one_in_n > 999999999) s.one_in_n = d.one_in_n;
  if (s.utc_offset_min < -12 * 60 || s.utc_offset_min > 14 * 60) s.utc_offset_min = d.utc_offset_min;
  uint8_t px = s.life_cell_px;
  if (!(px == 1 || px == 2 || px == 4 || px == 8 || px == 16)) s.life_cell_px = d.life_cell_px;
  if (s.life_timeout_idx >= sizeof LIFE_TIMEOUT_MIN / sizeof LIFE_TIMEOUT_MIN[0])
    s.life_timeout_idx = d.life_timeout_idx;
  if (s.life_dead_edges > 1) s.life_dead_edges = d.life_dead_edges;
  if (s.dial_reversed > 1) s.dial_reversed = 0;
  if (s.action_always > 1) s.action_always = 0;
  if (s.coin_style >= COIN_STYLE_COUNT) s.coin_style = COIN_LIST;
  if (s.dice_count < 1 || s.dice_count > 6) s.dice_count = 2;
  if (s.clock24_set > 1 || (s.clock24_set && (s.clock24_h < 40 || s.clock24_w < 20))) s.clock24_set = 0;
  if (s.ampm_set > 1 || (s.ampm_set && (s.ampm_h < 4 || s.ampm_w < 2))) s.ampm_set = 0;
  if (s.clock_layout_set > 1 || (s.clock_layout_set && (s.clock_h < 40 || s.clock_w < 20))) s.clock_layout_set = 0;
  if (s.default_action == DefaultAction::BinaryCoinRetired) s.default_action = DefaultAction::Coin;
  if (s.default_action == DefaultAction::TwoDiceRetired) s.default_action = DefaultAction::Dice;
  if (s.developer > 1) s.developer = 0;
  if (s.fire_firewall > 1) s.fire_firewall = 0;
  if (s.fire_loop > 1) s.fire_loop = 0;
  if (s.welcome_seen > 1) s.welcome_seen = 0;
  if (s.coin_count_off > 1) s.coin_count_off = 0;
  if (s.coin_history > 1) s.coin_history = 0;
  if (s.coin_keep > 1) s.coin_keep = 0;
  if (s.coin_hist_len > 64) s.coin_hist_len = 0;
  for (auto& v : s.sim_timeout) if (v >= LIFE_TIMEOUT_COUNT) v = 0;
  for (auto& v : s.sim_cell_px) if (v != 0 && v != 2 && v != 4 && v != 8 && v != 16) v = 0;
  for (auto& v : s.sim_dead_edges) if (v > 1) v = 0;
  for (auto& v : s.sim_flip_idx) if (v >= LIFE_FLIP_COUNT) v = 0;
  if (s.sim_timeout_xmas >= LIFE_TIMEOUT_COUNT) s.sim_timeout_xmas = 0;
  if (s.sim_timeout_ticker >= LIFE_TIMEOUT_COUNT) s.sim_timeout_ticker = 0;
  if (s.ticker_speed >= TICKER_SPEED_COUNT) s.ticker_speed = 0;
  if (s.ticker_len >= TICKER_LEN_COUNT) s.ticker_len = 0;
  if (s.ticker_mult >= TICKER_MULT_COUNT) s.ticker_mult = 0;
  if (s.ticker_candles >= TICKER_CANDLE_COUNT) s.ticker_candles = 0;
  if (s.ticker_ma >= TICKER_MA_COUNT) s.ticker_ma = 0;
  if (s.card_deck > 1) s.card_deck = 0;
  if (s.coin_anim_off > 1) s.coin_anim_off = 0;
  if (s.card_count_off > 1) s.card_count_off = 0;
  if (s.card_history > 1) s.card_history = 0;
  if (s.oneinn_count_on > 1) s.oneinn_count_on = 0;
  if (s.dice_total_off > 1) s.dice_total_off = 0;
  if (s.dice_count_on > 1) s.dice_count_on = 0;
  if (s.settle_code >= SETTLE_COUNT) s.settle_code = 0;
  if (s.bat_empty_code < BAT_EMPTY_MIN || s.bat_empty_code > BAT_EMPTY_MAX) s.bat_empty_code = 0;
  if (s.bat_warn_code < BAT_WARN_MIN || s.bat_warn_code > BAT_WARN_MAX) s.bat_warn_code = 0;
  if (s.maze_px != 0 && s.maze_px != 2 && s.maze_px != 4 && s.maze_px != 8 && s.maze_px != 16) s.maze_px = 0;
  if (s.default_action == DefaultAction::Sim && (s.action_slot >= 8 || s.action_slot == 6)) s.default_action = DefaultAction::Coin;  // anim::COUNT
  if (s.standby_after >= STANDBY_AFTER_COUNT) s.standby_after = 0;
  if (s.standby_full >= STANDBY_FULL_COUNT) s.standby_full = 0;
  if (s.tz_label >= TZ_LABEL_COUNT) s.tz_label = 0;
  s.tz_zone = 0;  // unused since 0.9.61 (D050): the zone is the offset and DST pair
  if (s.fire_lightning < FIRE_LIGHTNING_MIN || s.fire_lightning > FIRE_LIGHTNING_MAX) s.fire_lightning = 0;
  if (s.life_flip_idx >= LIFE_FLIP_COUNT)
    s.life_flip_idx = d.life_flip_idx;
}
}  // namespace

Settings& settings() { return live; }

// Shipped defaults. D100 (Alec, 2026-12-24) set most of them; the rest (marked "kept") are
// the earlier defaults, waiting on Alec's confirmation (Q53). Settings > Restore all
// defaults and Enter locked mode > Restore all defaults apply these too (restore_defaults).
void settings_defaults(Settings& s) {
  memset(&s, 0, sizeof s);
  // General
  s.default_action = DefaultAction::Coin;  // kept (D027)
  s.action_slot = 0;
  s.action_always = 0;                 // kept: Action button page dependent (D026)
  s.standby = StandbyStyle::Clock;     // kept (D027)
  s.standby_after = 0;                 // 2 min on a menu with no input (D045; confirmed D102)
  s.standby_full = 0;                  // kept: 10 min (D052)
  s.settle_code = 0;                   // 1 s before the power cut (Q56)
  s.dial_reversed = 0;                 // kept: normal
  // Clock (D100)
  s.utc_offset_min = -6 * 60;          // kept: US Central with US DST (D027)
  s.us_dst = 1;
  s.tz_label = TZ_LABEL_BOTH;          // D100: "US Central (UTC-6)"
  s.clock_24h = 0;                     // D100: 12 h
  s.clock_display = 0;                 // D100: time
  s.clock_battery = 0;                 // D100: no battery icon on the clock
  // RNG (D100)
  s.coin_style = COIN_TERMINAL;        // D100: the terminal face
  s.coin_anim_off = 0;                 // D100: flip animation true
  s.coin_count_off = 1;                // D100: show flip count false
  s.coin_history = 0;                  // D100: show flip history false
  s.coin_keep = 0;                     // D100: keep history between sessions false
  s.dice_count = 2;                    // D100
  s.flip_anim = 1;                     // D100: card flip animation true
  s.card_deck = 0;                     // D100: fresh deck every draw
  s.card_count_off = 1;                // D100 (read as "flip count false" for the card too)
  s.card_history = 0;                  // D100 (read as "history false" for the card too)
  s.one_in_n = 1000000;                // D100: 1 in a million
  s.oneinn_count_on = 0;               // D106: show draw count false
  s.dice_total_off = 0;                // D106: show total true
  s.dice_count_on = 0;                 // D106: show roll count false
  // Game of Life (D100)
  s.life_cell_px = 4;
  s.life_timeout_idx = 3;              // 8 min
  s.life_regen_on_loop = 1;            // new run at end true
  s.life_always_count = 0;
  s.life_end_stats = 0;
  s.life_dead_edges = 1;               // loop borders false
  s.life_flip_idx = 0;                 // random flips off
  // Simulations (D100): 4 px, loop borders false, flips off, standby after 8 min (code 0)
  for (int i = 0; i < 3; i++) { s.sim_cell_px[i] = 4; s.sim_dead_edges[i] = 1; s.sim_flip_idx[i] = 0; }
  s.maze_px = 4;
  s.fire_loop = 0;                     // induce loop fire false
  s.fire_firewall = 0;                 // firewall false
  s.fire_lightning = 0;                // every 32 gens
  s.ticker_speed = 0;                  // every update
  s.ticker_len = 0;                    // 128 gens
  s.ticker_mult = 2;                   // 1.25x
  s.ticker_candles = 0;                // off
  s.ticker_ma = 2;                     // 16 gens
  // Access
  s.unlocked_mask = 0;                 // locked demo mode (T018, D035)
  s.developer = 0;                     // D031
}

// D100: every setting back to its default, keeping what is not a preference: the unlock
// state (developer mode goes back to false, D102; with the box fully unlocked it can be
// switched on again), the intro flag, the dial direction (wiring), the time zone (the
// clock would jump) and the clock digit layouts (Alec's panel tuning). Kept history is
// cleared. Q53 asks Alec to confirm the kept list.
void restore_defaults() {
  const Settings old = live;
  settings_defaults(live);
  live.unlocked_mask = old.unlocked_mask;
  live.welcome_seen = old.welcome_seen;
  live.dial_reversed = old.dial_reversed;
  live.utc_offset_min = old.utc_offset_min;
  live.us_dst = old.us_dst;
  live.clock_layout_set = old.clock_layout_set; live.clock_h = old.clock_h; live.clock_w = old.clock_w;
  live.clock_gap = old.clock_gap; live.clock_cgap = old.clock_cgap; live.clock_edge = old.clock_edge;
  live.clock24_set = old.clock24_set; live.clock24_h = old.clock24_h; live.clock24_w = old.clock24_w;
  live.clock24_gap = old.clock24_gap; live.clock24_cgap = old.clock24_cgap; live.clock24_edge = old.clock24_edge;
  live.ampm_set = old.ampm_set; live.ampm_h = old.ampm_h; live.ampm_w = old.ampm_w; live.ampm_x = old.ampm_x;
  live.ampm_y = old.ampm_y; live.ampm_sp = old.ampm_sp; live.ampm_mw = old.ampm_mw;
  settings_save();
}

void settings_load() {
  EEPROM.begin(SECTOR);
  Blob b;
  // Accept this version or an older one with a shorter Settings: fields are only ever
  // appended, and every new field reads 0 = default, so an older record is copied in and
  // the rest left zero. Its CRC sits right after its own (shorter) payload.
  const uint8_t* p = EEPROM.getConstDataPtr();
  memcpy(&b, p, offsetof(Blob, s));
  const size_t head = offsetof(Blob, s);
  bool ok = b.magic == MAGIC && b.version >= 1 && b.version <= SETTINGS_VERSION && b.size >= 16 &&
            b.size <= sizeof(Settings) && b.size % 4 == 0;
  if (ok) {
    uint32_t crc;
    memcpy(&crc, p + head + b.size, sizeof crc);
    ok = crc == crc32(p, head + b.size);
  }
  if (ok) {
    memset(&live, 0, sizeof live);
    memcpy(&live, p + head, b.size);
    if (b.version != SETTINGS_VERSION) Serial.printf("[settings] loaded version %u, %u bytes\n", b.version, b.size);
    if (b.version < 3) {  // D035: older settings are Alec's bench box: fully unlocked, developer on
      live.unlocked_mask = unlock::all_unlocked_mask();
      live.developer = 1;
    }
    sanitize(live);
  } else {
    settings_defaults(live);
  }
}

bool settings_save() {
  Blob b;
  fill(b, live);
  if (memcmp(EEPROM.getConstDataPtr(), &b, sizeof b) == 0) return true;  // unchanged
  EEPROM.put(0, b);
  bool ok = EEPROM.commit();
  Serial.printf("[settings] saved to flash: %s\n", ok ? "ok" : "FAILED");  // USB debug only
  return ok;
}
