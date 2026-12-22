#include "wdog.h"
#include <LittleFS.h>
#include <hardware/watchdog.h>
#include <hardware/structs/watchdog.h>
#include <pico/time.h>
#include "rtc.h"

namespace {
constexpr uint32_t WDOG_MS = 8000;         // hardware limit is about 16.7 s
constexpr uint32_t WDOG_ALIVE_MS = 30000;  // longest blocking step allowed in the main loop
constexpr const char* PATH = "/hangs.bin";
volatile uint32_t alive_ms = 0;
uint8_t hung_stage = 0;  // stage of the previous boot if it ended in a watchdog reset
struct Log { uint32_t magic; uint16_t count; uint8_t last_stage, pad; int64_t last_unix; };
constexpr uint32_t MAGIC = 0x57444F47;
Log g_log{};
bool g_loaded = false;

bool fs_ok() {
  static bool tried = false, ok = false;
  if (!tried) { tried = true; ok = LittleFS.begin(); }
  return ok;
}

void load() {
  if (g_loaded) return;
  g_loaded = true;
  File f = LittleFS.open(PATH, "r");
  if (!f || f.read((uint8_t*)&g_log, sizeof g_log) != sizeof g_log || g_log.magic != MAGIC) g_log = Log{MAGIC, 0, 0, 0, 0};
}
}  // namespace

void wdog_start_early() {
  // watchdog_enable_caused_reboot(): true only for a timeout after watchdog_enable(), not
  // for a deliberate reboot (flashing, rp2040.reboot()).
  if (watchdog_enable_caused_reboot()) hung_stage = (uint8_t)watchdog_hw->scratch[0];
  watchdog_hw->scratch[0] = 1;
  watchdog_enable(WDOG_MS, true);
}

void wdog_stage(uint8_t s) {
  watchdog_hw->scratch[0] = s;
  alive_ms = to_ms_since_boot(get_absolute_time());
}

void wdog_alive() { alive_ms = to_ms_since_boot(get_absolute_time()); }

void wdog_feed_isr() {
  // 0.9.57: never feed once someone else has armed a short watchdog reboot. The reboot into
  // BOOTSEL for flashing (1200 baud touch, picotool) arms the watchdog for 10 ms; feeding
  // reloaded it to WDOG_MS, so the chip never reached BOOTSEL (unit 1, 2026-12-21).
  // Normally the remaining time stays near WDOG_MS, since this runs every 2 ms.
  if (watchdog_get_time_remaining_ms() < WDOG_MS / 2) return;
  if (to_ms_since_boot(get_absolute_time()) - alive_ms < WDOG_ALIVE_MS) watchdog_update();
}

void wdog_record_boot() {
  if (!hung_stage) return;
  if (!fs_ok()) return;
  load();
  g_log.count++;
  g_log.last_stage = hung_stage;
  int64_t t = 0;
  g_log.last_unix = rtc_read_unix(t) ? t : 0;
  File f = LittleFS.open(PATH, "w");
  if (f) f.write((const uint8_t*)&g_log, sizeof g_log);
  Serial.printf("[wdog] the last boot hung at stage %u (hang %u)\n", hung_stage, g_log.count);
}

uint16_t wdog_hang_count() {
  if (!fs_ok()) return 0;
  load();
  return g_log.count;
}

uint8_t wdog_last_hang_stage() {
  if (!fs_ok()) return 0;
  load();
  return g_log.last_stage;
}
