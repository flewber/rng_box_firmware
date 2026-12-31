// See trng_store.h. File: header, then the words from the oldest on. The file is deleted before
// any of its bits can be used, so a power loss can never replay them; if it cannot be deleted
// or fails its check, the bits are not used. (Deleted, not wiped: flash keeps old data until
// that spot is written again. Only simulations use these bits; the RNG pages draw fresh ones.)
#include "trng_store.h"
#include <LittleFS.h>
#include <trng.h>

namespace {
constexpr const char* PATH = "/trng_queue.bin";
constexpr const char* OLD_PATH = "/life_next.bin";  // Life's own prefetched grid, up to 1.0.3 (D020)
constexpr uint32_t MAGIC = 0x51524E47;
constexpr uint32_t CHUNK = 64;     // words
constexpr uint32_t MIN_SAVE = 32;  // fewer words are not worth a flash write
struct Header { uint32_t magic, words, check; };
bool started = false;

bool fs_ok() {
  static bool tried = false, ok = false;
  if (!tried) { tried = true; ok = LittleFS.begin(); }
  return ok;
}

uint32_t fnv(uint32_t h, const uint32_t* w, uint32_t n) {  // FNV-1a: catches a damaged file
  const uint8_t* p = (const uint8_t*)w;
  for (uint32_t i = 0; i < n * 4; i++) h = (h ^ p[i]) * 16777619u;
  return h;
}
}  // namespace

void trng_store_wake() {
  if (started) return;
  started = true;
  const uint32_t t0 = millis();
  uint32_t got = 0;
  if (fs_ok()) {
    LittleFS.remove(OLD_PATH);
    File f = LittleFS.open(PATH, "r");
    if (f) {
      Header h{};
      bool ok = f.read((uint8_t*)&h, sizeof h) == sizeof h && h.magic == MAGIC && h.words <= TRNG_QUEUE_WORDS;
      uint32_t buf[CHUNK], c = 2166136261u;
      for (uint32_t left = ok ? h.words : 0; ok && left;) {
        const uint32_t n = left < CHUNK ? left : CHUNK;
        ok = f.read((uint8_t*)buf, n * 4) == n * 4 && trng_queue_put(buf, n);
        c = fnv(c, buf, n);
        left -= n;
      }
      memset(buf, 0, sizeof buf);
      f.close();
      ok = ok && c == h.check;
      if (!LittleFS.remove(PATH)) ok = false;
      if (!ok) trng_queue_clear();
      got = trng_queue_level();
    }
  }
  trng_queue_fill(true);
  Serial.printf("[trng] queue: %lu bits read back in %lu ms\n", (unsigned long)got * 32, (unsigned long)(millis() - t0));
}

void trng_store_sleep() {
  if (!started) return;
  started = false;
  trng_queue_fill(false);
  const uint32_t t0 = millis(), words = trng_queue_level();
  bool ok = false;
  if (words >= MIN_SAVE && fs_ok()) {
    Header h{MAGIC, words, 2166136261u};
    for (uint32_t i = 0; i < words; i++) { const uint32_t w = trng_queue_peek(i); h.check = fnv(h.check, &w, 1); }
    File f = LittleFS.open(PATH, "w");
    if (f) {
      ok = f.write((const uint8_t*)&h, sizeof h) == sizeof h;
      uint32_t buf[CHUNK];
      for (uint32_t i = 0; ok && i < words; i += CHUNK) {
        const uint32_t n = words - i < CHUNK ? words - i : CHUNK;
        for (uint32_t k = 0; k < n; k++) buf[k] = trng_queue_peek(i + k);
        ok = f.write((const uint8_t*)buf, n * 4) == n * 4;
      }
      memset(buf, 0, sizeof buf);
      f.close();
      if (!ok) LittleFS.remove(PATH);  // flash full: go without
    }
  }
  trng_queue_clear();  // the file is now the only copy
  Serial.printf("[trng] queue: %lu bits %s in %lu ms\n", (unsigned long)words * 32, ok ? "saved" : "not saved", (unsigned long)(millis() - t0));
}

void trng_store_drop() {
  started = false;
  trng_queue_fill(false);
  trng_queue_clear();
  if (fs_ok()) LittleFS.remove(PATH);
}
