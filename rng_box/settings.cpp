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
  if (s.default_action == DefaultAction::Sim && (s.action_slot >= 8 || s.action_slot == 6)) s.default_action = DefaultAction::Coin;  // anim::COUNT
  if (s.standby_after >= STANDBY_AFTER_COUNT) s.standby_after = 0;
  if (s.standby_full >= STANDBY_FULL_COUNT) s.standby_full = 0;
  if (s.tz_label >= TZ_LABEL_COUNT) s.tz_label = 0;
  s.tz_zone = 0;  // unused since 0.9.61 (D050): the zone is the offset and DST pair
  if (s.fire_lightning < FIRE_LIGHTNING_MIN || s.fire_lightning > FIRE_LIGHTNING_MAX) s.fire_lightning = 0;
  if (s.life_flip_idx >= sizeof LIFE_FLIP_PER100 / sizeof LIFE_FLIP_PER100[0])
    s.life_flip_idx = d.life_flip_idx;
}
}  // namespace

Settings& settings() { return live; }

void settings_defaults(Settings& s) {
  memset(&s, 0, sizeof s);
  s.default_action = DefaultAction::Coin;  // D027
  s.action_slot = 0;
  s.standby = StandbyStyle::Clock;     // D027
  s.flip_anim = 1;
  s.coin_style = COIN_LIST;
  s.dice_count = 2;                    // D030
  s.one_in_n = 100;                    // D006
  s.utc_offset_min = -6 * 60;          // D027: US Central
  s.us_dst = 1;                        // D027
  s.tz_label = TZ_LABEL_STANDARD;      // D046: CST / CDT on the clock face
  s.clock_24h = 0;                     // D027: 12 h
  s.clock_display = 0;
  s.life_cell_px = 4;                  // D016
  s.life_timeout_idx = 3;              // 8 min, D017
  s.life_regen_on_loop = 1;
  s.life_always_count = 0;
  s.life_end_stats = 0;
  s.life_dead_edges = 0;               // borders loop, as before 0.6.0
  s.life_flip_idx = 0;                 // off
  s.unlocked_mask = 0;                 // locked demo mode (T018, D035)
  s.developer = 0;                     // D031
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
