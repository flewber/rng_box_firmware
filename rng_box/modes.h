// Mode interface. Each mode is one page reached from Home (Clock, Life) or the RNG menu
// (the six RNG modes). The UI (ui.cpp) owns navigation, standby and refresh; a mode owns
// its page content, its own sub-pages (gear overlays, editors, mode settings) and any
// background work. Mode bodies are stubs until T008 (RNG), T009 (Life), T010 (Clock).
#pragma once
#include <Adafruit_GFX.h>
#include "config.h"
#include "display.h"
#include "input.h"
#include "settings.h"

enum class ModeId : uint8_t { Coin, Dice, Card, OneInN, Clock, Life, Battery, Demo, Latch, Sim, Unlock, About, COUNT };
constexpr uint8_t RNG_MODE_COUNT = 4;  // ModeId 0..3 are the RNG menu entries, in order
inline bool is_rng_mode(ModeId m) { return (uint8_t)m < RNG_MODE_COUNT; }

class Mode {
 public:
  virtual const char* title() const = 0;
  // Page opened. Produces the first content (RNG: a fresh result, Life: a new run).
  virtual void enter() {}
  // Page closed (navigation or standby): stop background work, save what must persist.
  virtual void leave() {}
  // Dial click on the page or the Action button: act on this page (D006).
  virtual void generate() = 0;
  // Every input event while the page is open, before the UI's defaults. Return true if
  // consumed (turns, gear overlay, sub-pages, Back inside a sub-page). Unconsumed: Back
  // returns to the parent screen, Click and Action call generate(), Hold goes Home.
  virtual bool on_event(Event e) { (void)e; return false; }
  // Called every loop while the page is open. Return true to request a redraw.
  virtual bool tick(uint32_t now_ms) { (void)now_ms; return false; }
  virtual void render(GFXcanvas1& c) = 0;
  // Refresh hint for the redraw about to happen, asked once per redraw (D015). Life:
  // Full when a new seed starts, NoFull for animation frames.
  virtual Refresh refresh_hint() { return Refresh::Auto; }
  // True while the page uses a dial hold itself (it then reaches on_event as Event::Hold);
  // otherwise a dial hold goes Home (D006).
  virtual bool takes_hold() const { return false; }
  // True: the Action button runs the default action on every page of this mode, whatever
  // Settings > Action button says (D081: the clock).
  virtual bool action_is_default() const { return false; }
  // Idle time before auto-standby (D006: 10 min; Life has its own setting, D017).
  virtual uint32_t idle_timeout_ms() const { return standby_after_ms(); }  // D045
  // D015: leaving Life ends with a full refresh.
  virtual bool full_refresh_on_leave() const { return false; }
  // True when the page is done and the UI should go back (unlock code page, D035).
  virtual bool finished() const { return false; }
};

Mode& mode(ModeId id);
ModeId mode_for_action(DefaultAction a);
const char* action_name(DefaultAction a, uint8_t slot);  // "flip a coin", ...

// Mode-specific hooks the UI needs outside the mode page.
Mode& rng_mode(ModeId id);
void rng_clear_histories();  // D100: coin and card histories, RAM and kept   // mode_rng.cpp
Mode& clock_mode();          // mode_clock.cpp
Mode& life_mode();           // mode_life.cpp
Mode& latch_mode();         // mode_latch.cpp (T004/T022 latch check, from Settings)
// A latch test switched the box off: judge this wake, store the result; true = open the page.
bool latch_test_boot(WakeSource w, bool rtc_ok);
Mode& battery_mode();        // mode_battery.cpp (T026, from Settings)
Mode& demo_mode();           // mode_demo.cpp (T025, from Settings)
Mode& sim_mode();            // mode_sim.cpp (Home > Simulations, 0.9.0)
Mode& unlock_mode();         // mode_unlock.cpp (unlock codes, T018, D035)
Mode& about_mode();          // mode_unlock.cpp (Settings > About)
bool about_wants_code();     // its LOCKED version was clicked: open code entry (D038)
bool unlock_mode_unlocked_all();  // the last code was just entered on that page
bool unlock_mode_unlocked_any();  // D069: a valid new code was just entered on that page
void sim_select(uint8_t i);  // which animation (anim.h index) the next enter() plays
inline bool is_sim_mode(ModeId m) { return m == ModeId::Life || m == ModeId::Sim; }
inline bool is_settings_mode(ModeId m) { return m == ModeId::Battery || m == ModeId::Demo || m == ModeId::Latch; }
// Battery test (T026): the power sink is in the expansion slot (open the logger at boot);
// "B" serial dump of its log.
bool battery_resume_at_boot();
void battery_dump(Print& out);
void battery_burn_loop1();
void battery_ext_toggle();  // serial "L": bench check of the GP14 load board  // core 1 load while the test discharges
// Standby clock face for one minute (D006 option b). Must be a pure function of the
// minute, the settings and battery_low: it is re-rendered after a cold boot to restore
// the old-frame RAM for the next partial refresh (T002).
// fill, usb: the battery icon (draw::battery_icon_fill), drawn when Clock settings >
// Show battery is yes; otherwise the D006 low-battery mark.
void clock_render_standby(GFXcanvas1& c, int64_t unix_minute, bool battery_low, int8_t fill, bool usb);
bool clock_y2038_final_hour(int64_t utc);  // D107: the last hour before 0x7FFFFFFF
void clock_render_test(GFXcanvas1& c, const char* t);  // serial Y / y: "18:88" / "8:88" (spacing check)
// Default action "Life: load slot X": the next Life enter() loads this slot.
void life_request_slot(uint8_t slot);

// Bench statistics (serial D): rolls through the Roll dice page's own roll function.
void dice_dump(Print& out, uint32_t rolls);
