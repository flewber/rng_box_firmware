#include "display.h"
#include <SPI.h>
#include <GxEPD2_BW.h>
#include "config.h"
#include "settings.h"
#include "wdog.h"
#include <Fonts/FreeSansBold12pt7b.h>

namespace {
constexpr int W = cfg::SCREEN_W, H = cfg::SCREEN_H;

// T036 (bench): the panel's 4-grey full refresh. Command sequence and waveform table from
// ZinggJM/GxEPD2_4G (GPL-3.0, same author and licence as GxEPD2), GxEPD2_420_GDEY042T81
// _Init_4G() and _Update_4G(). It uses update 0xCF with this table, not the 0xF7 that
// hangs (T001). Pixel level from the two RAM planes (bit in 0x24, bit in 0x26):
// white 0 0, light grey 1 0, dark grey 0 1, black 1 1.
const uint8_t LUT_4G[] = {
    0x01, 0x0A, 0x1B, 0x0F, 0x03, 0x01, 0x01, 0x05, 0x0A, 0x01, 0x0A, 0x01, 0x01, 0x01,
    0x05, 0x08, 0x03, 0x02, 0x04, 0x01, 0x01, 0x01, 0x04, 0x04, 0x02, 0x00, 0x01, 0x01,
    0x01, 0x00, 0x00, 0x00, 0x00, 0x01, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x01, 0x01,
    0x01, 0x0A, 0x1B, 0x0F, 0x03, 0x01, 0x01, 0x05, 0x4A, 0x01, 0x8A, 0x01, 0x01, 0x01,
    0x05, 0x48, 0x03, 0x82, 0x84, 0x01, 0x01, 0x01, 0x84, 0x84, 0x82, 0x00, 0x01, 0x01,
    0x01, 0x00, 0x00, 0x00, 0x00, 0x01, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x01, 0x01,
    0x01, 0x0A, 0x1B, 0x8F, 0x03, 0x01, 0x01, 0x05, 0x4A, 0x01, 0x8A, 0x01, 0x01, 0x01,
    0x05, 0x48, 0x83, 0x82, 0x04, 0x01, 0x01, 0x01, 0x04, 0x04, 0x02, 0x00, 0x01, 0x01,
    0x01, 0x00, 0x00, 0x00, 0x00, 0x01, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x01, 0x01,
    0x01, 0x8A, 0x1B, 0x8F, 0x03, 0x01, 0x01, 0x05, 0x4A, 0x01, 0x8A, 0x01, 0x01, 0x01,
    0x05, 0x48, 0x83, 0x02, 0x04, 0x01, 0x01, 0x01, 0x04, 0x04, 0x02, 0x00, 0x01, 0x01,
    0x01, 0x00, 0x00, 0x00, 0x00, 0x01, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x01, 0x01,
    0x01, 0x8A, 0x9B, 0x8F, 0x03, 0x01, 0x01, 0x05, 0x4A, 0x01, 0x8A, 0x01, 0x01, 0x01,
    0x05, 0x48, 0x03, 0x42, 0x04, 0x01, 0x01, 0x01, 0x04, 0x04, 0x42, 0x00, 0x01, 0x01,
    0x01, 0x00, 0x00, 0x00, 0x00, 0x01, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x01, 0x01,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x02, 0x00, 0x00, 0x07, 0x17, 0x41, 0xA8, 0x32, 0x30,
};
static_assert(sizeof LUT_4G == 233, "4-grey table: 227 waveform bytes + 6 voltages");

// Driver class only: frames live in our own canvases, so no GxEPD2_BW page buffer.
// Subclassed for the 4-grey refresh, which needs the driver's protected SPI helpers.
class Epd : public GxEPD2_420_GDEY042T81 {
 public:
  using GxEPD2_420_GDEY042T81::GxEPD2_420_GDEY042T81;
  // One 4-grey full refresh of whole-screen planes (raw panel order, 15,000 bytes each).
  void grey_frame(const uint8_t* p24, const uint8_t* p26) {
    if (_hibernating) _reset();
    delay(10);
    _writeCommand(0x12);  // SWRESET
    delay(10);
    _writeCommand(0x0C);  // soft start
    _writeData(0x8B); _writeData(0x9C); _writeData(0xA4); _writeData(0x0F);
    _writeCommand(0x21); _writeData(0x00); _writeData(0x00);
    _writeCommand(0x3C); _writeData(0x03);  // border
    ram_area();
    _writeCommand(0x32); _writeData(LUT_4G, 227);
    _writeCommand(0x3F); _writeData(LUT_4G[227]);
    _writeCommand(0x03); _writeData(LUT_4G[228]);  // VGH
    _writeCommand(0x04); _writeData(LUT_4G[229]); _writeData(LUT_4G[230]); _writeData(LUT_4G[231]);  // VSH1 VSH2 VSL
    _writeCommand(0x2C); _writeData(LUT_4G[232]);  // VCOM
    _writeCommand(0x24); _writeData(p24, W * H / 8);
    ram_area();
    _writeCommand(0x26); _writeData(p26, W * H / 8);
    _writeCommand(0x21); _writeData(0x88); _writeData(0x00);  // both planes inverted
    _writeCommand(0x22); _writeData(0xCF);
    _writeCommand(0x20);
    _waitWhileBusy("grey", 5500);
    _power_is_on = false;
    _init_display_done = false;  // the next normal update starts from a reset
  }

 private:
  void ram_area() {
    _writeCommand(0x11); _writeData(0x03);
    _writeCommand(0x44); _writeData(0); _writeData((W - 1) / 8);
    _writeCommand(0x45); _writeData(0); _writeData(0); _writeData((H - 1) % 256); _writeData((H - 1) / 256);
    _writeCommand(0x4E); _writeData(0);
    _writeCommand(0x4F); _writeData(0); _writeData(0);
  }
};
Epd epd(cfg::PIN_EPD_CS, cfg::PIN_EPD_DC, cfg::PIN_EPD_RST, cfg::PIN_EPD_BUSY);
GFXcanvas1 next_frame(W, H), shown_frame(W, H);
// Grey mask (0.9.45): black where draw::grey() drew on next_frame since the last present.
GFXcanvas1 grey_mask(W, H);
bool shown_valid = false;
uint32_t partials_since_full = 0;
uint32_t updated_ms = 0;  // when the last update finished
bool updated = false;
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

void display_settle() {
  const uint32_t ms = SETTLE_MS[settle_idx(settings().settle_code)];
  while (updated && millis() - updated_ms < ms) { wdog_alive(); delay(5); }
}

// Q56: with these lines still high while the latch cuts the 3.3 V rail, unit 2's whole panel
// turned grey. Held low (or floating) it keeps its image (panel_off_test round 2, 2026-12-31).
void display_lines_low() {
  for (int pin : {cfg::PIN_EPD_RST, cfg::PIN_EPD_CS, cfg::PIN_EPD_DC, cfg::PIN_EPD_SCK, cfg::PIN_EPD_MOSI}) {
    gpio_init(pin);  // plain pin, output off, level 0
    gpio_set_dir(pin, GPIO_OUT);
  }
}

void display_lines_restore() {  // the box stayed on: the next update resets the panel first
  for (int pin : {cfg::PIN_EPD_CS, cfg::PIN_EPD_DC, cfg::PIN_EPD_RST}) gpio_put(pin, 1);
  gpio_set_function(cfg::PIN_EPD_SCK, GPIO_FUNC_SPI);
  gpio_set_function(cfg::PIN_EPD_MOSI, GPIO_FUNC_SPI);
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
  updated_ms = millis();
  updated = true;
  memcpy(shown_frame.getBuffer(), next_frame.getBuffer(), bytes);
  shown_valid = true;
  return full;
}

bool display_present(Refresh hint) {
  const bool r = present(hint);
  grey_mask.fillScreen(1);  // the next frame marks its own grey
  return r;
}

// T036 bench: 4-grey test frame. Four bands (white, light grey, dark grey, black) with
// their names in a contrasting level, and on the right a strip of the 1-bit 50%
// checkerboard used today, for comparison. Afterwards the "shown" frame is the frame
// rounded to black and white (light -> white, dark -> black), so the next normal update
// is a partial over the grey picture (step 2: do untouched grey pixels keep their grey?).
uint32_t display_grey_test() {
  static const char* const NAMES[4] = {"white", "light grey", "dark grey", "black"};
  GFXcanvas1& t = next_frame;  // labels, drawn with the usual rotation
  t.fillScreen(1);
  t.setTextColor(0);
  t.setFont(&FreeSansBold12pt7b);
  for (int b = 0; b < 4; b++) {
    t.setCursor(12, b * 75 + 46);
    t.print(NAMES[b]);
  }
  uint8_t* p24 = shown_frame.getBuffer();
  uint8_t* p26 = grey_mask.getBuffer();
  const uint8_t* tb = t.getBuffer();
  const int row = W / 8;
  for (int ry = 0; ry < H; ry++)
    for (int rb = 0; rb < row; rb++) {
      uint8_t a = 0, c = 0;
      for (int k = 0; k < 8; k++) {
        const int rx = rb * 8 + k;
        const int sx = W - 1 - rx, sy = H - 1 - ry;  // rotation 2: screen = raw turned 180
        const int band = sy / 75;
        const bool text = !(tb[ry * row + rb] & (0x80 >> k));
        int level = band;
        if (sx >= 300) level = ((sx + sy) & 1) ? 3 : 0;   // checkerboard strip
        else if (text) level = band < 2 ? 3 : 0;          // labels: black on light, white on dark
        a = a << 1 | (level == 1 || level == 3);
        c = c << 1 | (level >= 2);
      }
      p24[ry * row + rb] = a;
      p26[ry * row + rb] = c;
    }
  const uint32_t t0 = millis();
  epd.grey_frame(p24, p26);
  const uint32_t ms = millis() - t0;
  epd.hibernate();
  // shown = the black-and-white rounding: black where the 0x26 bit (dark or black) is set
  uint8_t* sf = shown_frame.getBuffer();
  for (int i = 0; i < W * H / 8; i++) sf[i] = (uint8_t)~p26[i];
  memcpy(next_frame.getBuffer(), sf, W * H / 8);
  grey_mask.fillScreen(1);
  shown_valid = true;
  partials_since_full = 0;
  return ms;
}
