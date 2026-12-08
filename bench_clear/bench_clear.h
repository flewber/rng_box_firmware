#pragma once
// bench_clear: in every carrier test sketch, holding Generate for 5 s clears the e-paper to
// white with a full refresh and puts the panel to sleep, so the box can be stored safely.
//
// Use: add `- dir: ../bench_clear` to the sketch's sketch.yaml and `#include <bench_clear.h>`.
// Nothing to call: the library runs on core 1 (it defines setup1/loop1, so a sketch that
// uses core 1 itself cannot include it). It does not pause core 0 (USB serial runs there);
// a display test that is still drawing when it fires may draw again afterwards.
// Pins: carrier (D024: Generate GP22, display GP0 to GP5). With -DRNG_BENCH, the old
// breadboard pins. Do not include it in a sketch that drives these pins for other uses
// (pin_scan) or in a sketch still on the old pins without RNG_BENCH.
#include <stdint.h>

constexpr uint32_t BENCH_CLEAR_HOLD_MS = 5000;

// Number of times the screen has been cleared since boot (for sketches that want to stop
// drawing afterwards).
uint32_t bench_clear_count();

