// RNG box: T020 bench tool for the direct TRNG driver (trng/, D018).
// USB serial only, no display. One command per line:
//   i                 info: settings, RNG_VERSION, counters
//   c <chain> <cnt>   set ring-oscillator chain length (0..3) and SAMPLE_CNT1
//   t [blocks]        throughput: read blocks with trng_read192 (default 1000)
//   h [blocks]        print blocks as hex, one per line (default 8)
//   b <blocks>        binary capture: "BIN <bytes>" line, raw bytes, "END ..." line.
//                     Failed blocks are skipped and counted. tools/trng_check.py reads it.
//   e [cnt] [blocks]  hardware error path: run blocks (default 50) at SAMPLE_CNT1 = cnt
//                     (default 1), print each block's error flags, then restore settings
//   f                 software fault path: inject TRNG_MAX_FAILS failures, call trng_u32()
//                     and check the fault handler ran and the next word still arrives
//   u <n> [draws]     histogram of trng_uniform(n) for 2 <= n <= 64 (default 60000 draws)
#include <trng.h>
#include "hardware/structs/trng.h"  // only for printing RNG_VERSION
#include <bench_clear.h>  // hold Generate 5 s: clear the screen to white

static uint8_t chain = TRNG_DEFAULT_CHAIN;
static uint32_t sample_cnt = TRNG_DEFAULT_SAMPLE_CNT;
static volatile uint32_t faults_seen = 0, fault_flags = 0;

// Bench fault handler: record and return, so the driver keeps retrying.
// The real firmware shows a "TRNG fault" screen instead and does not return.
static void bench_fault(uint32_t last_error) {
  faults_seen++;
  fault_flags = last_error;
}

static void print_flags(uint32_t e) {
  if (!e) Serial.print(" ok");
  if (e & TRNG_ERR_VN) Serial.print(" VN");
  if (e & TRNG_ERR_CRNGT) Serial.print(" CRNGT");
  if (e & TRNG_ERR_AUTOCORR) Serial.print(" AUTOCORR");
  if (e & TRNG_ERR_TIMEOUT) Serial.print(" TIMEOUT");
  if (e & TRNG_ERR_ZERO) Serial.print(" ZERO");
  if (e & TRNG_ERR_CONFIG) Serial.print(" CONFIG");
  if (e & TRNG_ERR_INJECTED) Serial.print(" INJECTED");
}

static void cmd_info() {
  trng_stats_t s = trng_get_stats();
  Serial.printf("chain %u sample_cnt %lu clk_sys %lu Hz RNG_VERSION 0x%02lx\n", chain,
                (unsigned long)sample_cnt, (unsigned long)rp2040.f_cpu(),
                (unsigned long)trng_hw->rng_version);
  Serial.printf("ok %lu failed %lu (vn %lu crngt %lu autocorr %lu timeout %lu zero %lu config %lu injected %lu) faults %lu\n",
                (unsigned long)s.blocks_ok, (unsigned long)s.blocks_failed, (unsigned long)s.err_vn,
                (unsigned long)s.err_crngt, (unsigned long)s.err_autocorr, (unsigned long)s.err_timeout,
                (unsigned long)s.err_zero, (unsigned long)s.err_config, (unsigned long)s.err_injected,
                (unsigned long)s.faults);
}

static void cmd_throughput(uint32_t blocks) {
  uint32_t out[6], ok = 0, fail = 0, worst = 0, t0 = micros();
  for (uint32_t i = 0; i < blocks; i++) {
    uint32_t t = micros();
    if (trng_read192(out)) ok++; else fail++;
    t = micros() - t;
    if (t > worst) worst = t;
  }
  uint32_t us = micros() - t0;
  double secs = us / 1e6;
  Serial.printf("chain %u sample_cnt %lu: %lu blocks in %.3f s, ok %lu fail %lu, mean %.0f us/block, worst %lu us\n",
                chain, (unsigned long)sample_cnt, (unsigned long)blocks, secs, (unsigned long)ok,
                (unsigned long)fail, (double)us / blocks, (unsigned long)worst);
  Serial.printf("good bits/s: %.0f; 120,000 bits (1 px Life grid at 50%%) in %.2f s\n",
                ok * 192 / secs, ok ? 120000.0 / (ok * 192 / secs) : -1.0);
}

static void cmd_hex(uint32_t blocks) {
  uint32_t out[6];
  for (uint32_t i = 0; i < blocks; i++) {
    bool good = trng_read192(out);
    for (int w = 0; w < 6; w++) Serial.printf("%08lx ", (unsigned long)out[w]);
    if (!good) print_flags(trng_get_stats().last_error);
    Serial.println();
  }
}

static void cmd_binary(uint32_t blocks) {
  uint32_t out[6], ok = 0, fail = 0, t0 = micros();
  Serial.printf("BIN %lu\n", (unsigned long)blocks * 24);
  while (ok < blocks) {
    if (trng_read192(out)) {
      Serial.write((const uint8_t *)out, sizeof out);  // EHR_DATA0..5, little-endian
      ok++;
    } else {
      fail++;
    }
  }
  Serial.flush();
  Serial.printf("\nEND ok %lu fail %lu us %lu chain %u sample_cnt %lu\n", (unsigned long)ok,
                (unsigned long)fail, (unsigned long)(micros() - t0), chain, (unsigned long)sample_cnt);
}

static void cmd_error_path(uint32_t cnt, uint32_t blocks) {
  if (!trng_configure(chain, cnt)) { Serial.println("bad sample count"); return; }
  uint32_t out[6], fails = 0;
  for (uint32_t i = 0; i < blocks; i++) {
    bool good = trng_read192(out);
    fails += !good;
    Serial.printf("block %lu:", (unsigned long)i);
    print_flags(good ? 0 : trng_get_stats().last_error);
    Serial.println();
  }
  trng_configure(chain, sample_cnt);
  Serial.printf("sample_cnt %lu: %lu of %lu blocks failed; restored sample_cnt %lu\n",
                (unsigned long)cnt, (unsigned long)fails, (unsigned long)blocks, (unsigned long)sample_cnt);
}

static void cmd_fault() {
  uint32_t before = faults_seen;
  trng_test_inject_failures(TRNG_MAX_FAILS);
  uint32_t v = trng_u32();  // must first exhaust the buffered block, so drain it
  for (int i = 0; i < 6 && faults_seen == before; i++) v = trng_u32();
  Serial.printf("fault handler calls: %lu (expected 1), flags", (unsigned long)(faults_seen - before));
  print_flags(fault_flags);
  Serial.printf(", then got 0x%08lx from a good block: %s\n", (unsigned long)v,
                faults_seen - before == 1 ? "PASS" : "FAIL");
}

static void cmd_uniform(uint32_t n, uint32_t draws) {
  if (n < 2 || n > 64) { Serial.println("n must be 2..64"); return; }
  uint32_t hist[64] = {};
  for (uint32_t i = 0; i < draws; i++) hist[trng_uniform(n)]++;
  double expect = (double)draws / n, chi2 = 0;
  for (uint32_t k = 0; k < n; k++) {
    double d = hist[k] - expect;
    chi2 += d * d / expect;
    Serial.printf("%lu:%lu ", (unsigned long)k, (unsigned long)hist[k]);
  }
  Serial.printf("\nchi-square %.1f with %lu degrees of freedom (mean %lu, sd about %.1f)\n", chi2,
                (unsigned long)(n - 1), (unsigned long)(n - 1), sqrt(2.0 * (n - 1)));
}

void setup() {
  Serial.begin(115200);
  for (uint32_t t0 = millis(); !Serial && millis() - t0 < 4000;) delay(10);
  trng_set_fault_handler(bench_fault);
  trng_configure(chain, sample_cnt);
  Serial.println("trng_bench ready (i c t h b e f u)");
}

void loop() {
  if (!Serial.available()) return;
  String line = Serial.readStringUntil('\n');
  line.trim();
  if (!line.length()) return;
  char cmd = line[0];
  unsigned long a = 0, b = 0;
  int n = sscanf(line.c_str() + 1, "%lu %lu", &a, &b);
  switch (cmd) {
    case 'i': cmd_info(); break;
    case 'c':
      if (n == 2 && trng_configure((uint8_t)a, b)) { chain = a; sample_cnt = b; }
      cmd_info();
      break;
    case 't': cmd_throughput(n >= 1 && a ? a : 1000); break;
    case 'h': cmd_hex(n >= 1 && a ? a : 8); break;
    case 'b': if (n >= 1 && a) cmd_binary(a); break;
    case 'e': cmd_error_path(n >= 1 && a ? a : 1, n == 2 && b ? b : 50); break;
    case 'f': cmd_fault(); break;
    case 'u': cmd_uniform(a, n == 2 && b ? b : 60000); break;
    default: Serial.println("commands: i c t h b e f u (see top of trng_bench.ino)");
  }
}
