// Enter unlock code (T018, D035). Reached from any LOCKED row and from Settings > Enter
// unlock code while the box is in locked demo mode.
//   Code (D038): a sequence of inputs, each a dial step clockwise, a dial step
//   counter-clockwise, or an Action press; shown as icons. Back deletes the last input
//   (Back with none: leave). The dial click enters it (Alec's idea: it quietly teaches the
//   dial click). Nothing on the page says how many inputs a code has (6); up to
//   MAX_INPUTS are taken, so the limit does not give it away.
//   A new valid code raises the level and lists what it unlocked. A used code says what
//   it unlocked before. A wrong code says so and keeps the digits for another try.
//   The last code: "Everything is unlocked", then the source-code QR, then Home.
//   Result pages: click or Back to go on.
#include <stdio.h>
#include <string.h>
#include "anim.h"
#include "draw.h"
#include "modes.h"
#include "panel_icons.h"
#include "qr_code.h"
#include "unlock.h"
#include "welcome.h"

namespace {
class UnlockMode : public Mode {
 public:
  const char* title() const override { return "Enter unlock code"; }
  void enter() override {
    page_ = Page::Edit;
    n_ = 0;
    seq_[0] = 0;
    hint_ = nullptr;
    finished_ = false;
    went_full_ = false;
    unlocked_ = false;
  }
  void generate() override {}
  bool finished() const override { return finished_; }
  bool unlocked_all() const { return went_full_; }
  bool unlocked_any() const { return unlocked_; }  // D069: a valid new code was entered here

  bool on_event(Event e) override {
    const bool go_on = e == Event::Click || e == Event::Back;
    switch (page_) {
      case Page::Edit: {
        char k = e == Event::TurnCW ? 'R' : e == Event::TurnCCW ? 'L' : e == Event::Action ? 'A' : 0;
        if (k) {
          if (n_ < unlock::MAX_INPUTS) { seq_[n_++] = k; seq_[n_] = 0; }
          hint_ = nullptr;
          return true;
        }
        if (e == Event::Back) {
          if (!n_) { finished_ = true; return true; }
          seq_[--n_] = 0;
          hint_ = nullptr;
          return true;
        }
        if (e != Event::Click || !n_) return true;
        uint8_t lvl = 0;
        unlock::Result res = unlock::try_code(seq_, &lvl);
        n_ = 0;
        seq_[0] = 0;
        Serial.printf("[unlock] code entered: %s, level %u\n",
                      res == unlock::Result::Invalid ? "not valid" : res == unlock::Result::Unlocked ? "unlocked" : "already used",
                      lvl);
        if (res == unlock::Result::Invalid) {
          hint_ = "That is not a valid code";
          return true;
        }
        lvl_ = lvl;
        unlocked_ = res == unlock::Result::Unlocked;
        if (res == unlock::Result::AlreadyUsed) page_ = Page::Used;
        else if (lvl >= unlock::CODES) { page_ = Page::Final; went_full_ = true; }
        else page_ = Page::Unlocked;
        return true;
      }
      case Page::Unlocked:
      case Page::Used:
        if (go_on) finished_ = true;
        return true;
      case Page::Qr:  // D079: after the source code page, Merry Christmas, then the main menu
        if (go_on) {
          page_ = Page::Xmas;
          anim::start(6);
          hint_until_ = 0;
          xmas_full_ = true;
        }
        return true;
      case Page::Final:
        if (go_on) page_ = Page::Qr;
        return true;
      case Page::Xmas:  // D077, D079: a stick hold ends it (main menu); any other input shows how
        if (e == Event::Hold) { finished_ = true; return true; }
        hint_until_ = millis() + HINT_MS;
        if (!hint_until_) hint_until_ = 1;
        return true;
    }
    return true;
  }

  void render(GFXcanvas1& c) override {
    static char buf[400];
    switch (page_) {
      case Page::Edit:
        render_edit(c);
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
      case Page::Xmas:
        anim::render(6, c);
        if (hint_until_) {  // bottom left, as the simulation strip
          const char* t = "Hold stick click to skip";
          const int16_t w = 252, h = 32, y = c.height() - h;
          c.fillRect(0, y, w, h, draw::WHITE);
          c.drawRect(0, y, w, h, draw::BLACK);
          c.drawRect(1, y + 1, w - 2, h - 2, draw::BLACK);
          draw::text_at(c, t, 8, c.height() - 10, draw::FONT_TINY);
        }
        return;
    }
  }
  // D077: the Merry Christmas page animates, and its skip hint hides after HINT_MS.
  bool tick(uint32_t now) override {
    if (page_ != Page::Xmas) return false;
    bool hint_off = hint_until_ && (int32_t)(now - hint_until_) >= 0;
    if (hint_off) hint_until_ = 0;
    // D093: once the maze has not changed for 3 s, the greeting is done: the main menu.
    if (anim::settled_ms() >= XMAS_DONE_MS) { finished_ = true; return true; }
    return anim::frame(6) || hint_off;
  }
  bool takes_hold() const override { return page_ == Page::Xmas; }
  // An hour of the greeting, then standby as usual (about 25 mA while it runs).
  uint32_t idle_timeout_ms() const override { return page_ == Page::Xmas ? 3600000UL : standby_after_ms(); }

  Refresh refresh_hint() override {
    if (page_ == Page::Xmas || xmas_full_) {
      const bool full = xmas_full_ | anim::take_full_request();
      xmas_full_ = false;
      return full ? Refresh::Full : Refresh::NoFull;
    }
    // D103: no periodic full refresh while a code is typed in (it stalled the page ~2 s in
    // the middle of a code); the next menu screen catches up.
    if (page_ == Page::Edit) return Refresh::NoFull;
    return page_ == Page::Qr ? Refresh::Full : Refresh::Auto;
  }

 private:
  enum class Page : uint8_t { Edit, Unlocked, Used, Final, Qr, Xmas };

  // The inputs so far as icons, up to 8 a row, centred, with a cursor bar after the last.
  void render_edit(GFXcanvas1& c) {
    draw::title(c, "Enter unlock code");
    constexpr int16_t STEP = 46, PER_ROW = 8, ROW_H = 52, TOP = 100;
    for (uint8_t i = 0; i <= n_ && i < unlock::MAX_INPUTS; i++) {
      const uint8_t row = i / PER_ROW, col = i % PER_ROW;
      const uint8_t in_row = (n_ >= (row + 1) * PER_ROW) ? PER_ROW : (n_ - row * PER_ROW) + 1;
      const int16_t x0 = (c.width() - (in_row - 1) * STEP) / 2, cx = x0 + col * STEP, cy = TOP + row * ROW_H;
      if (i < n_) draw::input_icon(c, cx, cy, seq_[i]);
      else c.fillRect(cx - 10, cy + 16, 20, 4, draw::BLACK);  // where the next input goes
    }
    draw::text_centered(c, hint_ ? hint_ : "Turn the dial or press Action", 222, draw::FONT_SMALL);
    hint_line(c, 266);
  }

  // "<Back icon> undo     <click icon> enter", with the icons printed on the box.
  static void hint_line(GFXcanvas1& c, int16_t baseline) {
    c.setFont(draw::FONT_SMALL);
    c.setTextSize(1);
    int16_t bx, by;
    uint16_t uw, ew, bh;
    c.getTextBounds("undo", 0, 0, &bx, &by, &uw, &bh);
    c.getTextBounds("enter", 0, 0, &bx, &by, &ew, &bh);
    constexpr int16_t PAD = 8, GAP = 40;
    const int16_t total = ICON_BACK_W + PAD + (int16_t)uw + GAP + ICON_CLICK_W + PAD + (int16_t)ew;
    int16_t x = (c.width() - total) / 2;
    const int16_t mid = baseline - 8;  // middle of lower-case letters
    c.drawBitmap(x, mid - ICON_BACK_H / 2, ICON_BACK, ICON_BACK_W, ICON_BACK_H, draw::BLACK);
    x += ICON_BACK_W + PAD;
    draw::text_at(c, "undo", x, baseline, draw::FONT_SMALL);
    x += (int16_t)uw + GAP;
    c.drawBitmap(x, mid - ICON_CLICK_H / 2 - 2, ICON_CLICK, ICON_CLICK_W, ICON_CLICK_H, draw::BLACK);
    x += ICON_CLICK_W + PAD;
    draw::text_at(c, "enter", x, baseline, draw::FONT_SMALL);
  }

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

  char seq_[unlock::MAX_INPUTS + 1] = {};
  uint8_t n_ = 0;
  Page page_ = Page::Edit;
  const char* hint_ = nullptr;
  uint8_t lvl_ = 0;
  bool finished_ = false, went_full_ = false, unlocked_ = false;
  static constexpr uint32_t HINT_MS = 6000, XMAS_DONE_MS = 3000;
  uint32_t hint_until_ = 0;
  bool xmas_full_ = false;
};

UnlockMode g_unlock;

// Settings > About (D037). Page 1: the emblem, "Created by Alec" and the version, all
// centred. A dial turn puts a box round the version. D096 (Alec, 2026-12-24): a click on it
// opens the About menu: Source code (the QR code and URL once fully unlocked, D017; before
// that "comes with the last unlock code"), Inside this box and Controls (the intro pages),
// Version (version and user access level). Click on a page or Back: the menu; Back on the
// menu: page 1; Back on page 1: Settings. While the version shows LOCKED (two or more codes
// left, D038), the click opens code entry instead. Action does nothing here.
class AboutMode : public Mode {
 public:
  const char* title() const override { return "About"; }
  void enter() override { finished_ = false; boxed_ = false; page_ = P_MAIN; sel_ = 0; open_code_ = false; }
  bool wants_code() { bool w = open_code_; open_code_ = false; return w; }
  void generate() override {}
  bool finished() const override { return finished_; }
  bool on_event(Event e) override {
    if (page_ == P_MENU) {
      if (e == Event::TurnCW && sel_ + 1 < N_ITEMS) sel_++;
      else if (e == Event::TurnCCW && sel_ > 0) sel_--;
      else if (e == Event::Click) page_ = (Page)(P_SOURCE + sel_);
      else if (e == Event::Back) page_ = P_MAIN;
      return true;
    }
    if (page_ != P_MAIN) {
      if (e == Event::Click || e == Event::Back) page_ = P_MENU;
      return true;
    }
    if (e == Event::TurnCW || e == Event::TurnCCW) boxed_ = true;
    else if (e == Event::Click && boxed_) {
      if (unlock::access_level() <= 1) { page_ = P_MENU; sel_ = 0; }
      else open_code_ = true;  // a LOCKED version opens code entry, like every LOCKED row
    }
    else if (e == Event::Back) finished_ = true;
    return true;
  }
  void render(GFXcanvas1& c) override {
    char v[24], lvl[40];
    snprintf(v, sizeof v, "v%s", cfg::FW_VERSION);
    snprintf(lvl, sizeof lvl, "User access level: %u", unlock::access_level());
    static const char* const BACK = "Click the stick to go back";
    switch (page_) {
      case P_MAIN: break;
      case P_MENU: {
        const char* items[N_ITEMS] = {"Source code", "Inside this box", "Controls", "Version"};
        draw::menu_page(c, "About", items, N_ITEMS, sel_);
        return;
      }
      case P_INSIDE: welcome::draw_overview(c, BACK); return;
      case P_CONTROLS: welcome::draw_controls(c, BACK); return;
      case P_VERSION:
        draw::title(c, "Version");
        draw::text_centered(c, v, 120, draw::FONT_MED);
        draw::text_centered(c, lvl, 170, draw::FONT_SMALL);
        return;
      case P_SOURCE:
        if (unlock::full()) {
          constexpr int16_t M = 6;
          const int16_t size = QR_N * M, x0 = (c.width() - size) / 2, y0 = 14;
          for (int y = 0; y < QR_N; y++)
            for (int x = 0; x < QR_N; x++)
              if (QR_ROWS[y][x] == '1') c.fillRect(x0 + x * M, y0 + y * M, M, M, draw::BLACK);
          draw::text_centered(c, QR_URL + 8, y0 + size + 24, draw::FONT_TINY);
          draw::text_centered(c, BACK, 292, draw::FONT_TINY);
        } else {
          draw::title(c, "Source code");
          draw::text_centered(c, "Comes with", 130, draw::FONT_SMALL);
          draw::text_centered(c, "the last unlock code", 160, draw::FONT_SMALL);
        }
        return;
    }
    draw::emblem_centered(c, 6);
    draw::text_centered(c, "Created by Alec", 244, draw::FONT_MED);
    // User access levels 4 to 2 (two or more codes left): no version, just LOCKED (D038).
    const bool show_v = unlock::access_level() <= 1;
    if (show_v) draw::text_centered(c, v, 284, draw::FONT_SMALL);
    else draw::locked_centered(c, 284);
    if (boxed_) {
      int16_t bx, by;
      uint16_t bw, bh;
      c.setFont(draw::FONT_SMALL);
      c.setTextSize(1);
      c.getTextBounds(show_v ? v : "LOCKED", 0, 0, &bx, &by, &bw, &bh);
      const int16_t w = (int16_t)bw + (show_v ? 24 : 70), x = (c.width() - w) / 2;
      c.drawRect(x, 260, w, 34, draw::BLACK);
      c.drawRect(x + 1, 261, w - 2, 32, draw::BLACK);
    }
  }

 private:
  enum Page : uint8_t { P_MAIN, P_MENU, P_SOURCE, P_INSIDE, P_CONTROLS, P_VERSION };
  static constexpr uint8_t N_ITEMS = 4;
  bool finished_ = false, boxed_ = false, open_code_ = false;
  Page page_ = P_MAIN;
  uint8_t sel_ = 0;
};
AboutMode g_about;
}  // namespace

Mode& about_mode() { return g_about; }
bool about_wants_code() { return g_about.wants_code(); }

Mode& unlock_mode() { return g_unlock; }
bool unlock_mode_unlocked_all() { return g_unlock.unlocked_all(); }
bool unlock_mode_unlocked_any() { return g_unlock.unlocked_any(); }
