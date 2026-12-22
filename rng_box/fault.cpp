#include "fault.h"
#include <trng.h>
#include "display.h"
#include "draw.h"
#include "input.h"
#include "power.h"
#include "rtc.h"
#include "wdog.h"

void fault(const char* what, const char* detail) {
  Serial.printf("FAULT: %s %s\n", what, detail ? detail : "");
  GFXcanvas1& c = display_canvas();
  draw::clear(c);
  draw::title(c, "Fault");
  draw::text_centered(c, what, 130, draw::FONT_MED);
  if (detail) draw::text_centered(c, detail, 170, draw::FONT_SMALL);
  draw::text_centered(c, "Press any button to restart", 260, draw::FONT_SMALL);
  display_present(Refresh::Full);  // full refresh: the panel state may be unknown
  rtc_scratch_write(0);            // panel content unknown to the next boot
  rtc_set_minute_alarm(false);     // no minute wakes over the fault screen
  rtc_clear_alarm_flags();
  power_release();                 // on battery with the latch, power is gone here
  while (input_raw_buttons()) { wdog_alive(); delay(10); }
  for (;;) {
    wdog_alive();  // the fault screen waits for a button: not a hang
    if (input_raw_buttons()) rp2040.reboot();
    delay(20);
  }
}

namespace {
void on_trng_fault(uint32_t last_error) {
  char detail[40];
  snprintf(detail, sizeof detail, "error flags 0x%02lX", (unsigned long)last_error);
  fault("TRNG fault", detail);
}
}  // namespace

void fault_install_trng_handler() { trng_set_fault_handler(on_trng_fault); }
