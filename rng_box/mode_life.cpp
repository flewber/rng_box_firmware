// Game of Life: STUB for T009. Shows the settings it will use. T009 adds the grid
// (cells drawn straight from the TRNG, D019), prefetch (D020), look-ahead end detection
// (D021), the gear and generation overlay (D016), save slots and the stats card.
#include "draw.h"
#include "modes.h"

namespace {
class LifeMode : public Mode {
 public:
  const char* title() const override { return "Game of Life"; }
  void enter() override {
    if (pending_slot_ >= 0) {
      loaded_slot_ = pending_slot_;  // T009: load the stored starting grid
      pending_slot_ = -1;
      new_seed_ = true;
    } else {
      generate();
    }
  }
  void generate() override {  // T009: start a run from the prefetched TRNG grid
    loaded_slot_ = -1;
    runs_++;
    new_seed_ = true;
  }
  void render(GFXcanvas1& c) override {
    char buf[40];
    draw::title(c, title());
    draw::text_centered(c, "Life (T009 stub)", 110, draw::FONT_MED);
    if (loaded_slot_ >= 0) snprintf(buf, sizeof buf, "slot %X", loaded_slot_);
    else snprintf(buf, sizeof buf, "run %lu", (unsigned long)runs_);
    draw::text_centered(c, buf, 160, draw::FONT_SMALL);
    snprintf(buf, sizeof buf, "%u px cells, timeout %u min", settings().life_cell_px,
             LIFE_TIMEOUT_MIN[settings().life_timeout_idx]);
    draw::text_centered(c, buf, 200, draw::FONT_SMALL);
  }
  Refresh refresh_hint() override {  // D015: full only when a new run starts
    Refresh r = new_seed_ ? Refresh::Full : Refresh::NoFull;
    new_seed_ = false;
    return r;
  }
  uint32_t idle_timeout_ms() const override {
    return LIFE_TIMEOUT_MIN[settings().life_timeout_idx] * 60UL * 1000UL;  // D017
  }
  bool full_refresh_on_leave() const override { return true; }  // D015
  void request_slot(uint8_t s) { pending_slot_ = s & 0x0F; }

 private:
  int pending_slot_ = -1, loaded_slot_ = -1;
  uint32_t runs_ = 0;
  bool new_seed_ = false;
};

LifeMode instance;
}  // namespace

Mode& life_mode() { return instance; }
void life_request_slot(uint8_t slot) { instance.request_slot(slot); }
