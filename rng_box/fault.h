// Visible failure: show a fault screen, hibernate the panel, invalidate the remembered
// panel content and release HOLD (power off). Never returns. On USB (HOLD kept) or
// without the latch, it waits for any button and then reboots.
#pragma once
#include <Arduino.h>

[[noreturn]] void fault(const char* what, const char* detail = nullptr);

// Installs the TRNG fault handler (D018): after TRNG_MAX_FAILS bad blocks in a row the
// driver calls it, and the device shows "TRNG fault" and shuts down instead of the
// driver's default LED blink (which would drain the battery under the latch).
void fault_install_trng_handler();
