// RNG box: direct driver for the RP2350 hardware TRNG. See trng.h.
//
// All section and table numbers refer to the RP2350 Datasheet, build
// f6dffdf503a8 (19/11/2026), section 12.12 "TRNG".
//
// Register access goes through the pico-sdk register struct (trng_hw), so the
// names match the datasheet. The static_asserts below check that the SDK's
// addresses agree with datasheet table 1372, so a mismatch fails the build.
//
// Not used on purpose: the SDK's pico_rand / get_rand_32() and arduino-pico's
// rp2040.hwrand32(). They stream raw ROSC samples with the health tests
// bypassed and mix them into a software PRNG (datasheet 12.12.4.2), which D018
// rules out. pico_rand also leaves TRNG_DEBUG_CONTROL with every bypass bit set
// and SAMPLE_CNT1 at 0, so this driver rewrites all settings before every block
// and checks them again before reading the result.
#include <Arduino.h>
#include <string.h>
#include "hardware/regs/addressmap.h"
#include "hardware/regs/trng.h"
#include "hardware/structs/trng.h"
#include "hardware/irq.h"
#include "hardware/resets.h"
#include "hardware/sync.h"
#include "hardware/structs/timer.h"
#include "trng.h"

// Datasheet 12.12.5: "The TRNG control registers start at a base address of
// 0x400f0000". Table 1372 gives the offsets.
static_assert(TRNG_BASE == 0x400f0000, "TRNG base address, datasheet 12.12.5");
#define TRNG_OFFSET_OK(field, off) \
  static_assert(offsetof(trng_hw_t, field) + TRNG_RNG_IMR_OFFSET == (off), "TRNG " #field " offset, datasheet table 1372")
TRNG_OFFSET_OK(rng_imr, 0x100);
TRNG_OFFSET_OK(rng_isr, 0x104);
TRNG_OFFSET_OK(rng_icr, 0x108);
TRNG_OFFSET_OK(trng_config, 0x10c);
TRNG_OFFSET_OK(ehr_data, 0x114);  // EHR_DATA0..5 at 0x114..0x128
TRNG_OFFSET_OK(rnd_source_enable, 0x12c);
TRNG_OFFSET_OK(sample_cnt1, 0x130);
TRNG_OFFSET_OK(trng_debug_control, 0x138);
TRNG_OFFSET_OK(trng_sw_reset, 0x140);
TRNG_OFFSET_OK(rst_bits_counter, 0x1bc);
static_assert(sizeof(((trng_hw_t *)0)->ehr_data) == 24, "EHR is 192 bits, datasheet table 1378");

// RNG_ISR bits (table 1374); RNG_ICR uses the same positions (table 1375).
constexpr uint32_t ISR_EHR_VALID = TRNG_RNG_ISR_EHR_VALID_BITS;        // bit 0
constexpr uint32_t ISR_AUTOCORR_ERR = TRNG_RNG_ISR_AUTOCORR_ERR_BITS;  // bit 1
constexpr uint32_t ISR_CRNGT_ERR = TRNG_RNG_ISR_CRNGT_ERR_BITS;        // bit 2
constexpr uint32_t ISR_VN_ERR = TRNG_RNG_ISR_VN_ERR_BITS;              // bit 3
constexpr uint32_t ISR_ERRORS = ISR_AUTOCORR_ERR | ISR_CRNGT_ERR | ISR_VN_ERR;
static_assert(ISR_EHR_VALID == 1 && ISR_AUTOCORR_ERR == 2 && ISR_CRNGT_ERR == 4 && ISR_VN_ERR == 8,
              "RNG_ISR bit positions, datasheet table 1374");

static bool hw_ready = false;
static bool need_reset = true;
static uint8_t cfg_chain = TRNG_DEFAULT_CHAIN;
static uint32_t cfg_sample_cnt = TRNG_DEFAULT_SAMPLE_CNT;
static uint32_t inject_left = 0;
static trng_stats_t stats = {};

// Buffered stream for trng_u32(): one checked block, handed out word by word.
static uint32_t block_buf[6];
static uint8_t block_left = 0;
static uint8_t consecutive_fails = 0;

// Bit pool for trng_bits(): the low pool_n bits of pool are unused random bits;
// bits above pool_n are always zero.
static uint32_t pool = 0;
static uint8_t pool_n = 0;

static void default_fault_handler(uint32_t last_error) {
  pinMode(LED_BUILTIN, OUTPUT);
  for (;;) {
    Serial.printf("TRNG fault: %u failed blocks in a row, last error flags 0x%02lx\n",
                  (unsigned)TRNG_MAX_FAILS, (unsigned long)last_error);
    for (int i = 0; i < 10; i++) {
      digitalWrite(LED_BUILTIN, i & 1);
      delay(100);
    }
  }
}
static trng_fault_handler_t fault_handler = default_fault_handler;

void trng_set_fault_handler(trng_fault_handler_t handler) {
  fault_handler = handler ? handler : default_fault_handler;
}

bool trng_configure(uint8_t chain, uint32_t sample_cnt) {
  // RND_SRC_SEL is 2 bits (table 1376). SAMPLE_CNT1 is 32 bits (table 1380); 0
  // is excluded because the datasheet (12.12.2) expects at least a few tens.
  if (chain > 3 || sample_cnt == 0) return false;
  cfg_chain = chain;
  cfg_sample_cnt = sample_cnt;
  return true;
}

void trng_test_inject_failures(uint32_t n) { inject_left = n; }

trng_stats_t trng_get_stats() { return stats; }

void trng_stop() {
  trng_queue_fill(false);
  if (hw_ready) trng_hw->rnd_source_enable = 0;  // table 1379
}

static void __not_in_flash_func(record_failure)(uint32_t err) {
  stats.blocks_failed++;
  stats.last_error = err;
  if (err & TRNG_ERR_VN) stats.err_vn++;
  if (err & TRNG_ERR_CRNGT) stats.err_crngt++;
  if (err & TRNG_ERR_AUTOCORR) stats.err_autocorr++;
  if (err & TRNG_ERR_TIMEOUT) stats.err_timeout++;
  if (err & TRNG_ERR_ZERO) stats.err_zero++;
  if (err & TRNG_ERR_CONFIG) stats.err_config++;
  if (err & TRNG_ERR_INJECTED) stats.err_injected++;
}

// Start collecting one block. irq: let its end raise TRNG_IRQ (the queue).
static void __not_in_flash_func(block_start)(bool irq) {
  // Stop the source, then start the block from a clean state.
  trng_hw->rnd_source_enable = 0;  // table 1379
  if (need_reset || (trng_hw->rng_isr & ISR_AUTOCORR_ERR)) {
    // AUTOCORR_ERR stops the RNG "until next reset" and cannot be cleared by
    // software (tables 1374, 1375); D018 resets after every failed block.
    // Table 1383: writing 1 to TRNG_SW_RESET resets the RNG internally. The
    // bootrom listing in 12.12.4.1 notes "Fixed delay is required after TRNG
    // soft reset" and reads the register twice; done the same way here.
    trng_hw->trng_sw_reset = 1;
    (void)trng_hw->trng_sw_reset;
    (void)trng_hw->trng_sw_reset;
    need_reset = false;
  }
  // Table 1386: discard any partly collected bits; needs the source disabled.
  trng_hw->rst_bits_counter = 1;
  // Table 1375: write 1 to clear VN_ERR, CRNGT_ERR and EHR_VALID.
  trng_hw->rng_icr = ISR_VN_ERR | ISR_CRNGT_ERR | ISR_EHR_VALID;
  // Table 1373: a set bit masks that interrupt. The queue is filled from the interrupt; a
  // direct read polls RNG_ISR with all of them masked.
  trng_hw->rng_imr = irq ? 0 : TRNG_RNG_IMR_BITS;
  // Table 1382: all three health tests and the von Neumann balancer on
  // (12.12.2: "At reset, these are all enabled by default"; set again here in
  // case other code changed them).
  trng_hw->trng_debug_control = 0;
  trng_hw->trng_config = cfg_chain;          // table 1376, RND_SRC_SEL
  trng_hw->sample_cnt1 = cfg_sample_cnt;     // table 1380, SAMPLE_CNTR1
  // 12.12.3: "To initiate TRNG generation, set the RND_SRC_EN bit". It runs
  // until a block is complete or a health test fails; RNG_ISR says which.
  trng_hw->rnd_source_enable = 1;
}

// Check and read the block that just ended. isr: RNG_ISR as seen; err: errors found so far.
static bool __not_in_flash_func(block_finish)(uint32_t out[6], uint32_t isr, uint32_t err) {
  if (isr & ISR_VN_ERR) err |= TRNG_ERR_VN;
  if (isr & ISR_CRNGT_ERR) err |= TRNG_ERR_CRNGT;
  if (isr & ISR_AUTOCORR_ERR) err |= TRNG_ERR_AUTOCORR;
  // Settings must still be ours (no other code touched the TRNG meanwhile).
  if (trng_hw->trng_debug_control != 0 || trng_hw->trng_config != cfg_chain ||
      trng_hw->sample_cnt1 != cfg_sample_cnt)
    err |= TRNG_ERR_CONFIG;

  // 12.12.3: "After successful generation, read the last result register,
  // EHR_DATA[5] to clear all of the result registers. If the result fails an
  // entropy check, no results are presented and the EHR_DATA[x] registers all
  // read as 0." So read 0..5 in order, and only after EHR_VALID without errors.
  uint32_t any = 0;
  if (!err) {
    for (int i = 0; i < 6; i++) {
      out[i] = trng_hw->ehr_data[i];
      any |= out[i];
    }
    if (!any) err |= TRNG_ERR_ZERO;  // all zero: no valid result (chance 2^-192 otherwise)
  }

  // 12.12.3: clear RND_SRC_EN when not in use. Then clear the status bits.
  trng_hw->rnd_source_enable = 0;
  trng_hw->rng_icr = ISR_VN_ERR | ISR_CRNGT_ERR | ISR_EHR_VALID;

  if (err) {
    memset(out, 0, 6 * sizeof(uint32_t));
    record_failure(err);
    need_reset = true;
    return false;
  }
  stats.blocks_ok++;
  return true;
}

static void hw_begin() {
  if (hw_ready) return;
  // RESETS bit 25 holds the TRNG in reset after power-up (section 7.5.3,
  // RESETS: RESET register). Cycling it also clears any settings left by
  // other code (for example pico_rand's bypass bits).
  reset_unreset_block_num_wait_blocking(RESET_TRNG);
  hw_ready = true;
  need_reset = false;
}

// ---------- the queue ----------
// One writer (the interrupt, or a direct read while the interrupt is off) and one reader (the
// main loop), so two free-running counters are enough: words used = q_head - q_tail.
static uint32_t queue[TRNG_QUEUE_WORDS];
static volatile uint32_t q_head = 0, q_tail = 0;
static volatile bool q_on = false;       // filling wanted
static volatile bool q_running = false;  // a block for the queue is being collected
static volatile uint32_t q_start_us = 0;
static volatile uint8_t q_fails = 0;     // failed blocks in a row
static uint32_t q_pool = 0;              // as pool / pool_n, for trng_q_bits()
static uint8_t q_pool_n = 0;

static inline uint32_t __not_in_flash_func(q_room)() { return TRNG_QUEUE_WORDS - (q_head - q_tail); }

static void __not_in_flash_func(q_push)(const uint32_t* w, uint32_t n) {
  uint32_t h = q_head;
  for (uint32_t i = 0; i < n; i++) queue[(h + i) % TRNG_QUEUE_WORDS] = w[i];
  __dmb();  // the words before the count that announces them
  q_head = h + n;
}

static void __not_in_flash_func(q_next)() {  // start the next block, if there is room for all of it
  q_running = q_on && q_room() >= 6 && q_fails < TRNG_MAX_FAILS;
  if (!q_running) return;
  q_start_us = timer_hw->timerawl;
  block_start(true);
}

static void __not_in_flash_func(q_irq)() {
  const uint32_t isr = trng_hw->rng_isr;
  if (!q_running || !(isr & (ISR_ERRORS | ISR_EHR_VALID))) {
    trng_hw->rng_imr = TRNG_RNG_IMR_BITS;  // not ours: never come back for the same event
    return;
  }
  uint32_t w[6];
  if (block_finish(w, isr, 0)) { q_fails = 0; q_push(w, 6); }
  else q_fails = q_fails + 1;
  q_next();
}

// Stop the block being collected (its bits are thrown away) so the hardware is free.
static void q_pause() {
  irq_set_enabled(TRNG_IRQ, false);
  if (q_running) {
    trng_hw->rnd_source_enable = 0;
    trng_hw->rng_imr = TRNG_RNG_IMR_BITS;
    q_running = false;
  }
}

static void q_resume() {
  if (!q_on) return;
  irq_clear(TRNG_IRQ);
  q_next();
  irq_set_enabled(TRNG_IRQ, true);
}

bool trng_read192(uint32_t out[6]) {
  memset(out, 0, 6 * sizeof(uint32_t));
  hw_begin();
  if (inject_left) {
    inject_left--;
    record_failure(TRNG_ERR_INJECTED);
    return false;
  }
  q_pause();
  block_start(false);
  uint32_t isr = 0, err = 0, t0 = micros();
  for (;;) {
    isr = trng_hw->rng_isr;
    if (isr & (ISR_ERRORS | ISR_EHR_VALID)) break;
    if (micros() - t0 > TRNG_BLOCK_TIMEOUT_US) {
      err |= TRNG_ERR_TIMEOUT;
      break;
    }
  }
  const bool ok = block_finish(out, isr, err);
  q_resume();
  return ok;
}

// Fill block_buf with a checked block. Retries without limit; after every
// TRNG_MAX_FAILS consecutive failures it calls the fault handler (D018).
static void checked_block(uint32_t out[6]) {
  for (;;) {
    if (trng_read192(out)) {
      consecutive_fails = 0;
      return;
    }
    if (++consecutive_fails >= TRNG_MAX_FAILS) {
      stats.faults++;
      fault_handler(stats.last_error);
      consecutive_fails = 0;  // handler returned: keep trying, never hand out unchecked bits
    }
  }
}

static void refill_block() {
  checked_block(block_buf);
  block_left = 6;
}

uint32_t trng_u32() {
  if (!block_left) refill_block();
  block_left--;
  uint32_t v = block_buf[block_left];
  block_buf[block_left] = 0;  // each word is handed out once
  return v;
}

uint64_t trng_seed64() {
  uint64_t hi = trng_u32();
  return (hi << 32) | trng_u32();
}

static inline uint32_t low_mask(unsigned k) { return k >= 32 ? 0xffffffffu : (1u << k) - 1; }

static uint32_t bits_from(uint32_t (*next_word)(), uint32_t& pool, uint8_t& pool_n, unsigned k) {
  if (k == 0) return 0;
  if (k > 32) k = 32;
  if (k <= pool_n) {
    uint32_t r = pool & low_mask(k);
    pool = k >= 32 ? 0 : pool >> k;
    pool_n -= k;
    return r;
  }
  // Use what is left in the pool (have < k bits), then top up from a new word.
  unsigned have = pool_n, need = k - have;  // 1 <= need <= 32, have <= 31
  uint32_t lo = pool, w = next_word();
  uint32_t r = lo | ((w & low_mask(need)) << have);
  pool = need >= 32 ? 0 : w >> need;
  pool_n = 32 - need;
  return r;
}

uint32_t trng_bits(unsigned k) { return bits_from(trng_u32, pool, pool_n, k); }
uint32_t trng_q_bits(unsigned k) { return bits_from(trng_q_u32, q_pool, q_pool_n, k); }

void trng_fill(uint32_t *dst, size_t n_words) {
  for (size_t i = 0; i < n_words; i++) dst[i] = trng_u32();
}

static uint32_t uniform_from(uint32_t (*bits)(unsigned), uint32_t n) {
  if (n <= 1) return 0;
  // Smallest k with 2^k >= n, then draw k bits until the value is below n.
  // Each draw is accepted with probability n / 2^k > 1/2. No modulo, so no bias.
  unsigned k = 32 - __builtin_clz(n - 1);
  for (;;) {
    uint32_t x = bits(k);
    if (x < n) return x;
  }
}

uint32_t trng_uniform(uint32_t n) { return uniform_from(trng_bits, n); }
uint32_t trng_q_uniform(uint32_t n) { return uniform_from(trng_q_bits, n); }

void trng_fresh() {
  memset(block_buf, 0, sizeof block_buf);
  block_left = 0;
  pool = 0;
  pool_n = 0;
}

void trng_queue_fill(bool on) {
  static bool installed = false;
  if (on == q_on) return;
  if (on) {
    hw_begin();
    if (!installed) {
      irq_set_exclusive_handler(TRNG_IRQ, q_irq);
      irq_set_priority(TRNG_IRQ, PICO_LOWEST_IRQ_PRIORITY);
      installed = true;
    }
    q_on = true;
    q_resume();
  } else {
    q_pause();
    q_on = false;
  }
}

bool trng_queue_filling() { return q_running; }
uint32_t trng_queue_level() { return q_head - q_tail; }

void trng_queue_service() {
  if (!q_on) return;
  if (q_running) {
    if (timer_hw->timerawl - q_start_us <= TRNG_BLOCK_TIMEOUT_US) return;
    q_pause();
    if (timer_hw->timerawl - q_start_us > TRNG_BLOCK_TIMEOUT_US) {  // still the same block
      record_failure(TRNG_ERR_TIMEOUT);
      need_reset = true;
      q_fails = q_fails + 1;
    }
  } else if (q_fails < TRNG_MAX_FAILS && q_room() < 6) return;  // full
  else q_pause();
  if (q_fails >= TRNG_MAX_FAILS) {
    stats.faults++;
    fault_handler(stats.last_error);
    q_fails = 0;  // handler returned: keep trying
  }
  q_resume();
}

uint32_t trng_q_u32() {
  if (q_head == q_tail) {  // empty: draw a block now
    uint32_t w[6];
    checked_block(w);  // the filling may have added words meanwhile; order does not matter then
    q_pause();
    if (q_room() >= 6) q_push(w, 6);
    q_resume();
    memset(w, 0, sizeof w);
  }
  __dmb();
  const uint32_t t = q_tail, v = queue[t % TRNG_QUEUE_WORDS];
  queue[t % TRNG_QUEUE_WORDS] = 0;  // each word is handed out once
  __dmb();
  q_tail = t + 1;
  return v;
}

uint32_t trng_queue_take(uint32_t* dst, uint32_t n) {
  const uint32_t have = trng_queue_level();
  if (n > have) n = have;
  for (uint32_t i = 0; i < n; i++) dst[i] = trng_q_u32();
  return n;
}

bool trng_queue_put(const uint32_t* src, uint32_t n) {
  q_pause();
  const bool ok = n <= q_room();
  if (ok) q_push(src, n);
  q_resume();
  return ok;
}

void trng_queue_clear() {
  q_pause();
  memset(queue, 0, sizeof queue);
  q_head = q_tail = 0;
  q_pool = 0;
  q_pool_n = 0;
  q_resume();
}

uint32_t trng_queue_peek(uint32_t i) { return i < trng_queue_level() ? queue[(q_tail + i) % TRNG_QUEUE_WORDS] : 0; }
