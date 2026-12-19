#include "display.h"
#include <SPI.h>
#include <GxEPD2_BW.h>
#include "config.h"

namespace {
constexpr int W = cfg::SCREEN_W, H = cfg::SCREEN_H;
// Driver class only: frames live in our own canvases, so no GxEPD2_BW page buffer.
GxEPD2_420_GDEY042T81 epd(cfg::PIN_EPD_CS, cfg::PIN_EPD_DC, cfg::PIN_EPD_RST, cfg::PIN_EPD_BUSY);
GFXcanvas1 next_frame(W, H), shown_frame(W, H);
// Grey mask (0.9.45): black where draw::grey() drew on next_frame since the last present.
GFXcanvas1 grey_mask(W, H);
bool shown_valid = false;
uint32_t partials_since_full = 0;
}  // namespace

void display_begin() {
  SPI.setSCK(cfg::PIN_EPD_SCK);
  SPI.setTX(cfg::PIN_EPD_MOSI);
  epd.init(0, false, 2, false);    // initial = false: partial refresh allowed (T002)
  epd.selectFastFullUpdate(true);  // 0xF7 hangs (T001)
  next_frame.setRotation(cfg::SCREEN_ROTATION);
  shown_frame.setRotation(cfg::SCREEN_ROTATION);
  grey_mask.setRotation(cfg::SCREEN_ROTATION);
  grey_mask.fillScreen(1);
}

GFXcanvas1& display_canvas() { return next_frame; }
GFXcanvas1& display_grey_mask() { return grey_mask; }
GFXcanvas1& display_shown_canvas() { return shown_frame; }
void display_set_shown_valid(bool valid) { shown_valid = valid; }

bool display_full_due() {
  return cfg::UI_PARTIALS_BEFORE_FULL && partials_since_full >= cfg::UI_PARTIALS_BEFORE_FULL;
}

static bool present(Refresh hint) {
  const size_t bytes = (size_t)W * H / 8;
  if (shown_valid && hint != Refresh::Full &&
      memcmp(next_frame.getBuffer(), shown_frame.getBuffer(), bytes) == 0)
    return false;
  bool full = !shown_valid || hint == Refresh::Full;
  if (hint == Refresh::Auto && cfg::UI_PARTIALS_BEFORE_FULL &&
      partials_since_full >= cfg::UI_PARTIALS_BEFORE_FULL)
    full = true;
  if (full) {
    Serial.printf("[epd] full refresh after %lu partials\n", (unsigned long)partials_since_full);  // USB debug only
    // Grey goes on with a partial refresh after the full one (draw::grey): the full refresh
    // gets the frame with its grey areas white (shown_frame is free to hold that), then a
    // partial adds the grey.
    uint8_t* nf = next_frame.getBuffer();
    uint8_t* sf = shown_frame.getBuffer();
    const uint8_t* gm = grey_mask.getBuffer();
    bool grey = false;
    for (size_t i = 0; i < bytes; i++) {
      sf[i] = nf[i] | (uint8_t)~gm[i];
      if (gm[i] != 0xFF) grey = true;
    }
    epd.writeImageForFullRefresh(grey ? sf : nf, 0, 0, W, H);
    epd.refresh(false);
    partials_since_full = 0;
    if (grey) {
      epd.writeImageToPrevious(sf, 0, 0, W, H);
      epd.writeImage(nf, 0, 0, W, H);
      epd.refresh(0, 0, W, H);
    }
  } else {
    epd.writeImageToPrevious(shown_frame.getBuffer(), 0, 0, W, H);
    epd.writeImage(next_frame.getBuffer(), 0, 0, W, H);
    epd.refresh(0, 0, W, H);
    partials_since_full++;
  }
  epd.hibernate();  // supply off at once: avoids the grey border ghost (T016)
  memcpy(shown_frame.getBuffer(), next_frame.getBuffer(), bytes);
  shown_valid = true;
  return full;
}

bool display_present(Refresh hint) {
  const bool r = present(hint);
  grey_mask.fillScreen(1);  // the next frame marks its own grey
  return r;
}
