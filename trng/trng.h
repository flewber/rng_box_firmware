// RNG box: direct driver for the RP2350 hardware TRNG (decision D018, task T020).
//
// Every random value on the device comes from here. Each 192-bit block is read
// straight from the TRNG entropy holding register (EHR) with the hardware health
// tests enabled. A block is used only if none of the tests flagged an error;
// otherwise it is thrown away, the TRNG is reset and the read is retried. There
// is no PRNG anywhere in this driver or the firmware (D019), and no fallback to
// another source: if the TRNG keeps failing, the fault handler runs.
//
// Reference: RP2350 Datasheet, section 12.12 "TRNG" (build f6dffdf503a8,
// 19/11/2026), register list in section 12.12.5, tables 1372 to 1388.
//
// Use: add "- dir: ../trng" under libraries in the sketch's sketch.yaml, then
// #include <trng.h>. Call from one core only; the driver keeps no locks.
#pragma once
#include <stdint.h>
#include <stddef.h>

// Settings for the entropy source (datasheet 12.12.2).
// RND_SRC_SEL picks one of four ring-oscillator inverter-chain lengths (0..3).
// SAMPLE_CNT1 is the number of clock cycles between two ROSC samples. The
// datasheet suggests chain length 0 or 1 with a sample count of 20 to 25 for
// about 2 ms per 192-bit block; larger counts are slower and fail the health
// tests less often. Bench (T020, 2026-12-08, carrier Pico 2 at 150 MHz): at 25, about 30% of
// blocks fail (mostly autocorrelation) and 3 in a row trip the fault handler; 175 to 300 pass
// the health tests but the bytes fail a chi-square check (z = 35.6 on 1 MB at 200); 1000 passes
// narrowly; 4000 passes cleanly (about 8.5 kbit/s, near the datasheet's "approximately
// 7.5 kb/s"). Provisional pending Alec's choice (planning Q26).
constexpr uint8_t TRNG_DEFAULT_CHAIN = 0;
constexpr uint32_t TRNG_DEFAULT_SAMPLE_CNT = 4000;

// Consecutive failed blocks before the fault handler runs (D018).
constexpr uint8_t TRNG_MAX_FAILS = 3;

// Give up waiting for one block after this long and count it as a failure.
// The datasheet (12.12.4) warns a block can take over 100 times the average.
constexpr uint32_t TRNG_BLOCK_TIMEOUT_US = 500000;

// Why a block was rejected (bit flags, may combine).
enum : uint32_t {
  TRNG_ERR_VN = 1u << 0,        // von Neumann: 32 identical collected bits in a row
  TRNG_ERR_CRNGT = 1u << 1,     // two consecutive 16-bit blocks were equal
  TRNG_ERR_AUTOCORR = 1u << 2,  // autocorrelation test failed four times in a row
  TRNG_ERR_TIMEOUT = 1u << 3,   // no result within TRNG_BLOCK_TIMEOUT_US
  TRNG_ERR_ZERO = 1u << 4,      // EHR read as all zero (means "no valid result")
  TRNG_ERR_CONFIG = 1u << 5,    // registers changed under us (another TRNG user)
  TRNG_ERR_INJECTED = 1u << 6,  // forced by trng_test_inject_failures()
};

struct trng_stats_t {
  uint32_t blocks_ok;      // blocks that passed and were handed out
  uint32_t blocks_failed;  // blocks rejected, any reason
  uint32_t err_vn, err_crngt, err_autocorr, err_timeout, err_zero, err_config, err_injected;
  uint32_t faults;         // times the fault handler was called
  uint32_t last_error;     // TRNG_ERR_* flags of the most recent failure
};

// Called after TRNG_MAX_FAILS consecutive failed blocks, with the error flags of
// the last failure. The main firmware sets one that shows a "TRNG fault" screen
// and does not return. The default prints to Serial and blinks the LED forever.
// If a handler does return, the driver resets its failure count and keeps trying:
// unchecked bits are never handed out.
typedef void (*trng_fault_handler_t)(uint32_t last_error);
void trng_set_fault_handler(trng_fault_handler_t handler);

// Optional: change the source settings (applied from the next block). Reads
// before this use the defaults above. Returns false if out of range.
bool trng_configure(uint8_t chain, uint32_t sample_cnt);

// One 192-bit block straight from the EHR. Returns false (and fills out with
// zeros) if any health test failed; the caller decides whether to retry.
// Does not use or disturb the buffered stream below.
bool trng_read192(uint32_t out[6]);

// 32 random bits from a buffered block. Retries failed blocks; runs the fault
// handler after TRNG_MAX_FAILS failures in a row.
uint32_t trng_u32();

// 64 random bits (two trng_u32 words). For IDs and the like; not for seeding a
// PRNG (D019: there is none).
uint64_t trng_seed64();

// k random bits (1 <= k <= 32) in the low bits of the result. Bits come from a
// bit pool refilled from trng_u32(), so small draws do not waste entropy. Every
// bit is used once.
uint32_t trng_bits(unsigned k);

// Bulk draw: fill dst with n_words random 32-bit words (e.g. a Life grid at one
// TRNG bit per cell, D019). Same checks as trng_u32().
void trng_fill(uint32_t *dst, size_t n_words);

// Uniform integer in 0..n-1 with no modulo bias: draws the fewest bits that can
// hold n-1 and rejects values >= n (on average fewer than 2 draws). n <= 1
// returns 0 without drawing.
uint32_t trng_uniform(uint32_t n);

// Forget every bit drawn earlier but not used yet, so the next trng_u32 / trng_bits /
// trng_uniform starts a new block: the result cannot exist before the call (D122).
void trng_fresh();

// ---------- the queue (D122): bulk bits for the simulations ----------
// A first in, first out store of 2^18 checked bits, filled by the TRNG interrupt whenever it is
// not full, so it fills while the CPU waits (a panel update, for example). Oldest bits go
// first; each bit is handed out once and its place is then set to zero. Full means stop:
// nothing is overwritten. The calls above never use it and may be mixed in freely: they
// pause the filling for the block they need.
constexpr uint32_t TRNG_QUEUE_WORDS = 1u << 13;  // x 32 bits = 2^18
void trng_queue_fill(bool on);     // start or stop filling; call from the core that draws
void trng_queue_service();         // call often from the main loop: timeouts and faults
uint32_t trng_queue_level();       // words ready
bool trng_queue_filling();
// As trng_u32, trng_bits and trng_uniform, from the queue. If it is empty they draw a new
// block at once, so they always return, just more slowly.
uint32_t trng_q_u32();
uint32_t trng_q_bits(unsigned k);
uint32_t trng_q_uniform(uint32_t n);
// For keeping it over a power-off. Take removes up to n words (oldest first) and returns how
// many; put appends (false if they do not fit). Clear forgets everything.
uint32_t trng_queue_take(uint32_t* dst, uint32_t n);
bool trng_queue_put(const uint32_t* src, uint32_t n);
void trng_queue_clear();
uint32_t trng_queue_peek(uint32_t i);  // bench statistics only: word i from the oldest, not removed

// Counters since boot, for the bench and the stats card.
trng_stats_t trng_get_stats();

// Bench only: make the next n blocks fail as if a health test had flagged them,
// to exercise the retry and fault path without touching the hardware settings.
void trng_test_inject_failures(uint32_t n);

// Stop the entropy source (saves power; datasheet 12.12.3). The next read
// starts it again.
void trng_stop();
