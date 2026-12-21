// Dial, Back and Action inputs. MINIMAL STAND-IN for T006: debounce for the buttons
// polled from a 2 ms timer interrupt, a pin-change interrupt quadrature decoder for the
// dial; both feed a 16-event queue. T006 replaces the
// internals (detent rest state, PIO or table decoder, tuned timings) behind this API.
#pragma once
#include <Arduino.h>

enum class Event : uint8_t { None, TurnCW, TurnCCW, Click, Hold, Back, Action, ActionHold };

// What woke the board (power-latch.md "Firmware sequence"). PowerOn = no button held
// and no alarm flag: first power, USB plug-in, reset, or a tap released before boot.
enum class WakeSource : uint8_t { PowerOn, Alarm, Dial, Action, Back };

constexpr uint8_t BTN_DIAL = 1, BTN_ACTION = 2, BTN_BACK = 4;

void input_begin();             // pull-ups, decoder; records buttons already held
uint8_t input_held_at_boot();
uint8_t input_early_held();   // buttons seen by the early constructor sample (T037)
uint32_t input_early_us();    // when that sample ran, us since boot (0: never)   // BTN_* mask sampled in input_begin()
uint8_t input_raw_buttons();    // BTN_* mask right now, no debounce
WakeSource input_wake_from(uint8_t buttons);  // priority Action, Dial, Back
// A press that woke the board is consumed by the wake itself: ignore the buttons that
// are down now until they are released (no Click or Back event from the wake press).
void input_suppress_held();
void input_flush();             // drop queued events and partial dial steps
Event input_poll(uint32_t now_ms);  // next queued event, or None (now_ms unused since 0.6.0)
