// Enter unlock code (T018, D035). Reached from any LOCKED row and from Settings > Enter
// unlock code while the box is in locked demo mode.
//   Code: six digits on the digit editor (turn = digit, click = next, then [Unlock]).
//   Only the dial click enters: the Action button does nothing here, so the click is the
//   one way to select (Alec's idea: it quietly teaches the dial click).
//   A new valid code raises the level and lists what it unlocked. A used code says what
//   it unlocked before. A wrong code says so and keeps the digits for another try.
//   The last code: "Everything is unlocked", then the source-code QR, then Home.
//   Result pages: click or Back to go on.
#include <stdio.h>
#include "digit_editor.h"
#include "draw.h"
#include "modes.h"
#include "qr_code.h"
#include "unlock.h"

namespace {
class UnlockMode : public Mode {
 public:
  const char* title() const override { return "Enter unlock code"; }
  void enter() override {
    page_ = Page::Edit;
    ed_.begin(0, unlock::CODE_DIGITS, false, "Unlock");
    hint_ = nullptr;
    finished_ = false;
    went_full_ = false;
  }
  void generate() override {}
  bool finished() const override { return finished_; }
  bool unlocked_all() const { return went_full_; }

  bool on_event(Event e) override {
    if (e == Event::Action) return true;  // only the dial click enters (D035)
    const bool go_on = e == Event::Click || e == Event::Back;
    switch (page_) {
      case Page::Edit: {
        DigitEditor::Result r = ed_.on_event(e);
        if (r == DigitEditor::Result::Cancelled) { finished_ = true; return true; }
        if (r != DigitEditor::Result::Saved) return true;
        uint8_t lvl = 0;
        unlock::Result res = unlock::try_code(ed_.value(), &lvl);
        Serial.printf("[unlock] code entered: %s, level %u\n",
                      res == unlock::Result::Invalid ? "not valid" : res == unlock::Result::Unlocked ? "unlocked" : "already used",
                      lvl);
        if (res == unlock::Result::Invalid) {
          hint_ = "That is not a valid code";
          ed_.begin(ed_.value(), unlock::CODE_DIGITS, false, "Unlock");
          return true;
        }
        lvl_ = lvl;
        if (res == unlock::Result::AlreadyUsed) page_ = Page::Used;
        else if (lvl >= unlock::CODES) { page_ = Page::Final; went_full_ = true; }
        else page_ = Page::Unlocked;
        return true;
      }
      case Page::Unlocked:
      case Page::Used:
      case Page::Qr:
        if (go_on) finished_ = true;
        return true;
      case Page::Final:
        if (go_on) page_ = Page::Qr;
        return true;
    }
    return true;
  }

  void render(GFXcanvas1& c) override {
    static char buf[400];
    switch (page_) {
      case Page::Edit:
        ed_.render(c, "Enter unlock code", hint_ ? hint_ : "6 digits, from a present");
        return;
      case Page::Unlocked:
        snprintf(buf, sizeof buf, "You unlocked:\n%s\n\nClick to continue.", unlock::level_items(lvl_));
        draw::text_page(c, "Unlocked!", buf, 0, true);
        return;
      case Page::Used:
        snprintf(buf, sizeof buf, "That code was already used to unlock:\n%s\n\nClick to continue.",
                 unlock::level_items(lvl_));
        draw::text_page(c, "Code already used", buf, 0, true);
        return;
      case Page::Final:
        snprintf(buf, sizeof buf, "That was the last code. You unlocked:\n%s\n\nEvery feature of the box is "
                 "now unlocked. Click to continue.", unlock::level_items(lvl_));
        draw::text_page(c, "Everything is unlocked", buf, 0);
        return;
      case Page::Qr:
        render_qr(c);
        return;
    }
  }

  Refresh refresh_hint() override { return page_ == Page::Qr ? Refresh::Full : Refresh::Auto; }

 private:
  enum class Page : uint8_t { Edit, Unlocked, Used, Final, Qr };

  // The source repo as a QR code, 6 px a module, with the URL under it.
  void render_qr(GFXcanvas1& c) {
    draw::title(c, "The source code");
    constexpr int16_t M = 6;
    const int16_t size = QR_N * M, x0 = (c.width() - size) / 2, y0 = 56;
    for (int y = 0; y < QR_N; y++)
      for (int x = 0; x < QR_N; x++)
        if (QR_ROWS[y][x] == '1') c.fillRect(x0 + x * M, y0 + y * M, M, M, draw::BLACK);
    c.setFont(draw::FONT_TINY);
    c.setTextSize(1);
    int16_t bx, by;
    uint16_t bw, bh;
    const char* url = QR_URL + 8;  // without "https://"
    c.getTextBounds(url, 0, 0, &bx, &by, &bw, &bh);
    c.setCursor((c.width() - (int16_t)bw) / 2 - bx, y0 + size + 22);
    c.print(url);
    draw::text_centered(c, "Click to finish", 294, draw::FONT_TINY);
  }

  DigitEditor ed_;
  Page page_ = Page::Edit;
  const char* hint_ = nullptr;
  uint8_t lvl_ = 0;
  bool finished_ = false, went_full_ = false;
};

UnlockMode g_unlock;

// Settings > About (Alec, 2026-12-17): the emblem, "Created by Alec", the firmware
// version and mode, and the source link. The QR code only once fully unlocked: the repo
// stays private until then (D017). Click, Back or Action: back to Settings.
class AboutMode : public Mode {
 public:
  const char* title() const override { return "About"; }
  void enter() override { finished_ = false; }
  void generate() override {}
  bool finished() const override { return finished_; }
  bool on_event(Event e) override {
    if (e == Event::Click || e == Event::Back || e == Event::Action) finished_ = true;
    return true;
  }
  void render(GFXcanvas1& c) override {
    char v[48];
    snprintf(v, sizeof v, "Firmware v%s, mode %u", cfg::FW_VERSION, unlock::mode_number());
    if (unlock::full()) {
      // Emblem top left, QR top right with the version under it, credit and URL below.
      draw::emblem(c, 8, 4, 1);  // 200 x 200
      constexpr int16_t M = 5;
      const int16_t size = QR_N * M, x0 = c.width() - size - 12, y0 = 12;
      for (int y = 0; y < QR_N; y++)
        for (int x = 0; x < QR_N; x++)
          if (QR_ROWS[y][x] == '1') c.fillRect(x0 + x * M, y0 + y * M, M, M, draw::BLACK);
      c.setFont(draw::FONT_TINY);
      c.setTextSize(1);
      c.setCursor(x0, y0 + size + 22);
      c.print(v + 9);  // "v0.9.34, mode 0" under the QR code
      draw::text_centered(c, "Created by Alec", 250, draw::FONT_MED);
      draw::text_centered(c, QR_URL + 8, 288, draw::FONT_TINY);
    } else {
      draw::emblem(c, (c.width() - 200) / 2, 10, 1);
      draw::text_centered(c, "Created by Alec", 252, draw::FONT_MED);
      draw::text_centered(c, v, 284, draw::FONT_TINY);
    }
  }

 private:
  bool finished_ = false;
};
AboutMode g_about;
}  // namespace

Mode& about_mode() { return g_about; }

Mode& unlock_mode() { return g_unlock; }
bool unlock_mode_unlocked_all() { return g_unlock.unlocked_all(); }
