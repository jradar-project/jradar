// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
#include "ui/first_setup.hpp"

#include <Arduino.h>

#include "board/sd_card.hpp"
#include "settings.hpp"
#include "ui/place_search.hpp"
#include "ui/screens.hpp"
#include "ui/text.hpp"
#include "ui/theme.hpp"
#include "ui/ui.hpp"
#include "update/updater.hpp"

LV_FONT_DECLARE(font_logo)

namespace first_setup {
namespace {

enum Step : int8_t { Logo = -1, Welcome, Files, Place, Try, kSteps };
Step step = Welcome;
bool running = false;
bool loading = false;  // the user wants the files
bool waiting = false;  // to begin with it: the daily search is just running
bool saidLater = false;  // goes on while they are being loaded

// The page shows this state; another one needs a new page.
struct Shown {
  sd_card::State card;
  updater::State update;
  bool filling, missing, names;
  bool operator==(const Shown& o) const {
    return card == o.card && update == o.update && filling == o.filling && missing == o.missing && names == o.names;
  }
};
Shown shown;
lv_obj_t* progress = nullptr;

Shown present() {
  const auto s = updater::status();
  return {sd_card::state(), s.state, s.filling, updater::cardIncomplete(), place_search::available()};
}

bool hasNetwork() { return !settings::wifi().ssid.isEmpty(); }
bool filesNeeded() { return sd_card::state() != sd_card::State::Ready || updater::cardIncomplete(); }

void go(Step s) {
  step = s;
  if (step == Files && !filesNeeded()) step = Place;
  ui::backTo(build);
}
void next() { go(Step(step + 1)); }

void finish() {
  running = false;
  settings::setSetupOpen(false);
  ui::home();
}

lv_obj_t* addText(lv_obj_t* screen, int y, const char* s, bool muted = false) {
  lv_obj_t* label = lv_label_create(screen);
  lv_obj_set_width(label, kScreenW - 32);
  lv_label_set_text(label, s);
  lv_obj_set_pos(label, 16, y);
  lv_obj_set_style_text_line_space(label, 3, 0);
  if (muted) {
    lv_obj_set_style_text_font(label, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(theme::current().textMuted), 0);
  }
  return label;
}

// The recommended way is large and stands out, the other one is below it.
void addButtons(lv_obj_t* screen, const char* first, lv_event_cb_t onFirst, const char* second = nullptr,
                lv_event_cb_t onSecond = nullptr) {
  if (first) {
    lv_obj_t* b = ui::addButton(screen, first, onFirst);
    lv_obj_set_size(b, kScreenW - 32, 48);
    lv_obj_align(b, LV_ALIGN_BOTTOM_MID, 0, second ? -56 : -12);
    lv_obj_set_style_bg_color(b, lv_color_hex(theme::current().primary), 0);
  }
  if (second) {
    lv_obj_t* b = ui::addButton(screen, second, onSecond);
    lv_obj_set_size(b, kScreenW - 32, 40);
    lv_obj_align(b, LV_ALIGN_BOTTOM_MID, 0, -8);
  }
}

void skip(lv_event_t*) { next(); }

// The logo as in the README, and after two seconds how to go on.
void logo(lv_obj_t* screen) {
  struct Part { const char* glyph; uint32_t color; int x; };
  // the font has one glyph for each color of the picture, see tools/make_logo.py
  static constexpr Part kParts[] = {{"a", 0x2E9E5B, 28}, {"b", 0xF0B400, 28}, {"c", 0x2E9E5B, 120}, {"d", 0x8594A0, 135}};
  for (const auto& p : kParts) {
    lv_obj_t* label = lv_label_create(screen);
    lv_label_set_text_static(label, p.glyph);
    lv_obj_set_style_text_font(label, &font_logo, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(p.color), 0);
    lv_obj_set_pos(label, p.x, 44);
  }
  lv_obj_t* slogan = lv_label_create(screen);
  lv_label_set_text_static(slogan, text::kSlogan);
  lv_obj_align(slogan, LV_ALIGN_TOP_MID, 0, 142);

  static lv_obj_t* hint;
  hint = lv_label_create(screen);
  lv_label_set_text_static(hint, text::kSetupTouch);
  lv_obj_set_style_text_color(hint, lv_color_hex(theme::current().textMuted), 0);
  lv_obj_align(hint, LV_ALIGN_TOP_MID, 0, 196);
  lv_obj_set_hidden(hint, true);
  ui::addTimer(screen, [] { lv_obj_set_hidden(hint, false); }, 2000);
  lv_obj_add_event_cb(screen, [](lv_event_t*) {
    if (!lv_obj_is_hidden(hint)) next();
  }, LV_EVENT_CLICKED, nullptr);
}

void welcome(lv_obj_t* screen) {
  addText(screen, 48, text::kSetupWelcome);
  if (hasNetwork()) {  // the setup was interrupted
    addButtons(screen, text::kSetupGoOn, skip, text::kSetupOtherWifi, [](lv_event_t*) { ui::open(screens::wifi); });
  } else {
    addButtons(screen, text::kSetupWifi, [](lv_event_t*) { ui::open(screens::wifi); }, text::kSetupNotNow, skip);
  }
}

void showProgress() {
  if (!progress) return;
  const auto s = updater::status();
  char buf[96] = "";
  if (s.state == updater::State::Loading && s.totalKb) {
    snprintf(buf, sizeof(buf), text::kSetupLoaded, unsigned(s.doneKb + 512) / 1024, unsigned(s.totalKb + 512) / 1024, s.problem[0] ? "\n" : "", s.problem);
  } else {
    snprintf(buf, sizeof(buf), "%s", text::kLoading);
  }
  lv_label_set_text(progress, buf);
}

void startLoading(lv_event_t*) {
  loading = true;
  waiting = !updater::checkOwn(true);
  ui::rebuild();
}

void files(lv_obj_t* screen) {
  using C = sd_card::State;
  if (shown.card != C::Ready) {
    addText(screen, 48, shown.card == C::WrongFormat ? text::kSdFormat : text::kSetupNoCard);
    addButtons(screen, text::kSetupCardThere, [](lv_event_t*) {
      screens::readCard();
      go(Files);
    }, text::kSetupNoCardNow, skip);
    return;
  }
  if (!hasNetwork()) {
    addText(screen, 48, text::kSetupFilesLater);
    addButtons(screen, text::kSetupGoOn, skip);
    return;
  }
  if (loading) {
    if (shown.update == updater::State::Failed) {
      addText(screen, 48, text::kSetupFilesFailed);
      addText(screen, 122, updater::status().problem, true);
      addButtons(screen, text::kUpdateAgain, startLoading, text::kSetupGoOn, skip);
      return;
    }
    addText(screen, 48, text::kSetupFilesLoading);
    progress = addText(screen, 122, "");
    showProgress();
    addButtons(screen, nullptr, nullptr, text::kSetupMeanwhile, [](lv_event_t*) {
      saidLater = true;
      next();
    });
    return;
  }
  addText(screen, 48, text::kSetupFiles);
  addButtons(screen, text::kUpdateFillCard, startLoading, text::kSetupNotNow, skip);
}

void place(lv_obj_t* screen) {
  addText(screen, 48, text::kSetupPlace);
  if (!shown.names) {
    addText(screen, 100, loading && saidLater ? text::kSetupNamesSoon : text::kSetupNoNames, true);
  }
  addButtons(screen, shown.names ? text::kSetupChoosePlace : text::kSetupTypeCoordinates,
             [](lv_event_t*) { place_search::ask(true, next); }, text::kSetupFrankfurt, skip);
}

void tryIt(lv_obj_t* screen) {
  addText(screen, 48, text::kHelpEntries[0].body);
  addText(screen, 136, text::kSetupHelp, true);
  addButtons(screen, text::kUpdateRadar, [](lv_event_t*) { finish(); });
}

void tick() {
  if (waiting) waiting = !updater::checkOwn(true);
  if (step == Files && !filesNeeded()) {
    next();
    return;
  }
  if (!(present() == shown)) ui::rebuild();
  else showProgress();
}

}  // namespace

bool needed() { return settings::setupOpen() || !hasNetwork(); }

void start() {
  step = hasNetwork() ? Welcome : Logo;  // not again if the setup was interrupted
  running = true;
  loading = waiting = saidLater = false;
  settings::setSetupOpen(true);
  ui::open(build);
}

void networkFound() {
  if (running && step == Welcome) next();
}

void build(lv_obj_t* screen) {
  static constexpr const char* kTitles[kSteps] = {text::kSetupTitleWelcome, text::kSdCard, text::kSetupTitlePlace, nullptr};
  if (step == Logo) {
    logo(screen);
    return;
  }
  shown = present();
  progress = nullptr;
  lv_obj_t* title = lv_label_create(screen);
  lv_label_set_text(title, step == Try ? text::kHelpEntries[0].title : kTitles[step]);
  lv_obj_set_pos(title, 16, 16);
  // Where am I, and how much is left?
  for (int i = 0; i < kSteps; ++i) {
    lv_obj_t* dot = lv_obj_create(screen);
    lv_obj_remove_style_all(dot);
    lv_obj_set_size(dot, 8, 8);
    lv_obj_set_pos(dot, kScreenW - 16 - (kSteps - i) * 14 + 6, 22);
    lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(dot, lv_color_hex(i == step ? theme::current().primary : theme::current().surface), 0);
  }
  switch (step) {
    case Welcome: welcome(screen); break;
    case Files: files(screen); break;
    case Place: place(screen); break;
    default: tryIt(screen);
  }
  ui::addTimer(screen, tick, 300);
}

#if CYD_DEBUG
void test(int s) {
  running = true;
  loading = waiting = saidLater = false;
  step = Step(s);
  if (ui::showing(build)) ui::rebuild();
  else ui::open(build);
}
#endif

}  // namespace first_setup
