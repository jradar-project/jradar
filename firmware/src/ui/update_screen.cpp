// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
#include "ui/update_screen.hpp"

#include <Arduino.h>

#include "board/sd_card.hpp"
#include "settings.hpp"
#include "ui/screens.hpp"
#include "ui/text.hpp"
#include "ui/theme.hpp"
#include "ui/ui.hpp"
#include "update/updater.hpp"
#include "version.hpp"

namespace update_screen {
namespace {

using updater::State;
constexpr int kBarW = 296;

State built = State::Idle;  // the page belongs to this state
bool builtFilling = false;
lv_obj_t* progress = nullptr;
lv_obj_t* bar = nullptr;

lv_obj_t* addText(lv_obj_t* list, const char* s, bool muted, const lv_font_t* font = &lv_font_montserrat_14) {
  lv_obj_t* label = lv_label_create(list);
  lv_obj_set_width(label, lv_pct(100));
  lv_label_set_text(label, s);
  lv_obj_set_style_text_font(label, font, 0);
  if (muted) lv_obj_set_style_text_color(label, lv_color_hex(theme::current().textMuted), 0);
  return label;
}

// Up to three buttons side by side at the bottom, the first one stands out.
void addButtons(lv_obj_t* screen, std::initializer_list<std::pair<const char*, lv_event_cb_t>> buttons) {
  const int n = int(buttons.size()), w = (kScreenW - 12 - 6 * (n - 1)) / n;
  int i = 0;
  for (const auto& b : buttons) {
    lv_obj_t* o = ui::addButton(screen, b.first, b.second);
    lv_obj_set_size(o, w, 44);
    lv_obj_align(o, LV_ALIGN_BOTTOM_LEFT, 6 + i * (w + 6), -5);
    lv_obj_set_style_pad_all(o, 0, 0);
    if (i++ == 0) lv_obj_set_style_bg_color(o, lv_color_hex(theme::current().primary), 0);
  }
}

void formatSize(char* out, size_t size, uint32_t kb) {
  if (kb < 1024) snprintf(out, size, "%u KB", unsigned(kb));
  else snprintf(out, size, "%.1f MB", kb / 1024.0f);
}

void showProgress(const updater::Status& s) {
  if (!progress) return;
  const uint32_t percent = s.totalKb ? min<uint32_t>(100, s.doneKb * 100ull / s.totalKb) : 0;
  char done[16], total[16];
  formatSize(done, sizeof(done), s.doneKb);
  formatSize(total, sizeof(total), s.totalKb);
  lv_label_set_text_fmt(progress, "%u %%   %s / %s%s%s", unsigned(percent), done, total, s.problem[0] ? "\n" : "", s.problem[0] ? (std::string(s.problem) + text::kUpdateRetry).c_str() : "");
  lv_obj_set_width(bar, max<int>(4, kBarW * int(percent) / 100));
}

void addProgress(lv_obj_t* list, const updater::Status& s) {
  lv_obj_t* track = lv_obj_create(list);
  lv_obj_remove_style_all(track);
  lv_obj_set_size(track, kBarW, 12);
  lv_obj_set_style_bg_color(track, lv_color_hex(theme::current().surface), 0);
  lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(track, 6, 0);
  bar = lv_obj_create(track);
  lv_obj_remove_style_all(bar);
  lv_obj_set_size(bar, 4, 12);
  lv_obj_set_style_bg_color(bar, lv_color_hex(theme::current().primary), 0);
  lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(bar, 6, 0);
  progress = addText(list, "", true);
  showProgress(s);
}

void tick() {
  const auto s = updater::status();
  if (s.state != built || s.filling != builtFilling) ui::rebuild();
  else if (s.state == State::Loading || s.state == State::Installing) showProgress(s);
}

void addVersion(lv_obj_t* list) {
  char buf[80];
  snprintf(buf, sizeof(buf), "%s %s", kProduct, kVersion);
  addText(list, buf, false, LV_FONT_DEFAULT);
  if (updater::wentBack()) addText(list, text::kUpdateWentBack, false);
}

void addSettings(lv_obj_t* list) {
  auto entry = [list](const char* format, bool on, lv_event_cb_t cb) {
    char buf[48];
    snprintf(buf, sizeof(buf), format, on ? text::kOn : text::kOff);
    screens::addEntry(list, LV_SYMBOL_EYE_OPEN, buf, cb);
  };
  entry(text::kUpdateDaily, settings::updateSearch(), [](lv_event_t*) {
    settings::setUpdateSearch(!settings::updateSearch());
    ui::rebuild();
  });
  entry(text::kUpdateTest, settings::updateTest(), [](lv_event_t*) {
    settings::setUpdateTest(!settings::updateTest());
    ui::rebuild();
  });
}

}  // namespace

void build(lv_obj_t* screen) {
  const auto s = updater::status();
  built = s.state;
  builtFilling = s.filling;
  progress = bar = nullptr;
  ui::addHeader(screen, text::kUpdates);
  lv_obj_t* list = screens::addList(screen);
  const bool hasCard = sd_card::state() == sd_card::State::Ready;
  char buf[96], size[16];
  bool buttons = true;
  switch (s.state) {
    case State::Idle:
    case State::UpToDate: {
      addVersion(list);
      const int32_t ago = updater::checkedAgo();
      if (s.state == State::UpToDate && ago >= 0) {
        if (ago < 60) snprintf(buf, sizeof(buf), "%s", text::kUpdateNewest);
        else if (ago < 7200) snprintf(buf, sizeof(buf), text::kUpdateNewestMin, int(ago / 60));
        else snprintf(buf, sizeof(buf), text::kUpdateNewestHours, int(ago / 3600));
        addText(list, buf, true);
      } else if (s.problem[0]) {
        addText(list, s.problem, true);
      }
      if (updater::cardIncomplete()) {
        addText(list, text::kUpdateCardEmpty, false);
        screens::addEntry(list, LV_SYMBOL_SD_CARD, text::kUpdateFillCard, [](lv_event_t*) { updater::checkOwn(); });
      }
      addSettings(list);
      addButtons(screen, {{text::kUpdateCheck, [](lv_event_t*) { updater::check(); }}});
      break;
    }
    case State::Checking:
      addVersion(list);
      addText(list, text::kUpdateChecking, true);
      addButtons(screen, {{text::kCancel, [](lv_event_t*) { updater::cancel(); }}});
      break;
    case State::Available:
      formatSize(size, sizeof(size), s.totalKb);
      if (s.filling) {
        snprintf(buf, sizeof(buf), text::kUpdateFillSize, size);
        addText(list, buf, false);
        addButtons(screen, {{text::kUpdateLoad, [](lv_event_t*) { updater::load(); }}, {text::kCancel, [](lv_event_t*) { ui::back(); }}});
        break;
      }
      snprintf(buf, sizeof(buf), text::kUpdateNew, s.name.c_str(), size);
      addText(list, buf, false, LV_FONT_DEFAULT);
      for (const auto& c : updater::changes()) {
        snprintf(buf, sizeof(buf), text::kUpdateNewIn, c.name.c_str());
        addText(list, buf, true);
        for (const auto& t : c.text) addText(list, ("- " + t).c_str(), false);
      }
      if (!hasCard) {
        addText(list, text::kUpdateNeedsCard, false);
        buttons = false;
        break;
      }
      addButtons(screen, {{text::kUpdateLoad, [](lv_event_t*) { updater::load(); }},
                          {text::kUpdateLater, [](lv_event_t*) { updater::later(); ui::home(); }},
                          {text::kUpdateSkip, [](lv_event_t*) { updater::skip(); ui::home(); }}});
      break;
    case State::Loading:
      if (s.filling) snprintf(buf, sizeof(buf), "%s", text::kUpdateFilling);
      else snprintf(buf, sizeof(buf), text::kUpdateLoading, s.name.c_str());
      addText(list, buf, false, LV_FONT_DEFAULT);
      addProgress(list, s);
      addText(list, text::kUpdateMeanwhile, true);
      addButtons(screen, {{text::kUpdateRadar, [](lv_event_t*) { ui::home(); }}, {text::kCancel, [](lv_event_t*) { updater::cancel(); }}});
      break;
    case State::Ready:
      snprintf(buf, sizeof(buf), text::kUpdateReady, s.name.c_str());
      addText(list, buf, false, LV_FONT_DEFAULT);
      addText(list, text::kUpdateReadyText, true);
      addButtons(screen, {{text::kUpdateInstall, [](lv_event_t*) { updater::install(); }},
                          {text::kUpdateLater, [](lv_event_t*) { updater::later(); ui::home(); }}});
      break;
    case State::Installing:
      snprintf(buf, sizeof(buf), text::kUpdateInstalling, s.name.c_str());
      addText(list, buf, false, LV_FONT_DEFAULT);
      addProgress(list, s);
      addText(list, text::kUpdateRestarts, true);
      buttons = false;
      break;
    case State::Failed:
      addText(list, text::kUpdateFailed, false, LV_FONT_DEFAULT);
      addText(list, s.problem, true);
      addText(list, text::kUpdateKept, true);
      // Without a version there is nothing to load: begin with the question for one.
      addButtons(screen, {{text::kUpdateAgain, [](lv_event_t*) {
                             if (updater::status().version) updater::load();
                             else updater::check();
                           }}});
  }
  if (buttons) {
    lv_obj_set_height(list, kScreenH - ui::kHeaderHeight - 56);
    lv_obj_align(list, LV_ALIGN_TOP_MID, 0, ui::kHeaderHeight + 2);
  }
  ui::addTimer(screen, tick, 300);
}

}  // namespace update_screen
