// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
#include "ui/emergency_view.hpp"

#include <algorithm>

#include "radar/emergency_news.hpp"
#include "radar/geo.hpp"
#include "radar/mcdu_entry.hpp"
#include "radar/view.hpp"
#include "settings.hpp"
#include "ui/screens.hpp"
#include "ui/text.hpp"
#include "ui/theme.hpp"
#include "ui/ui.hpp"

namespace emergency_view {
namespace {

using Entry = EmergencyTracker::Entry;

AdsbClient* client = nullptr;
Entry shown;            // last known state of the one on the info screen
bool active = false;    // is it still an emergency?
EmergencyNews news;
lv_obj_t* info = nullptr;

const char* meaning(Emergency e) {
  return e == Emergency::Hijack ? text::kHijack
         : e == Emergency::Radio ? text::kRadioFailure
                                 : text::kEmergency;
}
int code(Emergency e) {
  return e == Emergency::Hijack ? 7500 : e == Emergency::Radio ? 7600 : 7700;
}

geo::Offset fromCenter(const Entry& e) {
  const auto& c = ::settings::radar();  // the regular center, also while following
  float lat, lon;
  view::positionNow(e.aircraft, e.receivedMs, lat, lon);
  return geo::offset(c.lat, c.lon, lat, lon);
}

std::vector<Entry> list() {
  std::vector<Entry> out;
  const int limit = ::settings::emergencyNm();
  if (limit == 0) return out;
  for (const auto& e : client->emergencies()) {
    if (e.confirmed() && (limit >= ::settings::kWorldwide || fromCenter(e).distance() <= limit)) {
      out.push_back(e);
    }
  }
  std::sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) {
    return fromCenter(a).distance() < fromCenter(b).distance();
  });
  return out;
}

const char* name(const Aircraft& a) {
  return a.callsign[0] ? a.callsign : a.registration[0] ? a.registration : a.hex;
}

void refreshInfo() {
  active = false;
  for (const auto& e : client->emergencies()) {
    if (!strcmp(e.aircraft.hex, shown.aircraft.hex)) {
      shown = e;
      active = true;
    }
  }
  const auto& a = shown.aircraft;
  const auto o = fromCenter(shown);
  int bearing = int(lroundf(atan2f(o.east, o.north) / geo::kDegToRad));
  if (bearing < 0) bearing += 360;
  char altitude[16] = "?";
  if (a.hasAltitude) snprintf(altitude, sizeof(altitude), "%d ft", int(a.altitudeFt));
  char buf[200];
  snprintf(buf, sizeof(buf), "%s  %s  %s\n%s\n%s  %+d ft/min\n%d kt  %03d°\n%s", name(a),
           a.registration, a.type, meaning(a.emergency()), altitude, a.verticalRate, a.speedKt,
           a.track, active ? "" : text::kNoLongerActive);
  char where[40];
  snprintf(where, sizeof(where), text::kFromCenter, int(lroundf(o.distance())), bearing);
  const std::string all = std::string(buf) + (active ? where : "");
  lv_label_set_text(info, all.c_str());
}

void follow(const Entry& e) {
  ::settings::Radar r = view::active();
  r.rangeNm = 50;
  r.minFl = band::kGround;
  r.maxFl = band::kUnlimited;
  view::follow(e.aircraft, e.receivedMs, true, r);
}

void buildInfo(lv_obj_t* screen) {
  char title[24];
  snprintf(title, sizeof(title), text::kSquawk, code(shown.aircraft.emergency()));
  lv_obj_set_style_text_color(ui::addHeader(screen, title),
                              lv_color_hex(theme::current().alert), 0);
  info = lv_label_create(screen);
  lv_obj_set_width(info, kScreenW - 20);
  lv_obj_set_style_text_line_space(info, 5, 0);
  lv_obj_align(info, LV_ALIGN_TOP_LEFT, 10, ui::kHeaderHeight + 10);
  lv_obj_t* map = ui::addButton(screen, text::kMap, [](lv_event_t*) {
    follow(shown);
    ui::home();
  });
  lv_obj_set_size(map, 308, 44);
  lv_obj_align(map, LV_ALIGN_BOTTOM_MID, 0, -6);
  lv_obj_set_style_bg_color(map, lv_color_hex(theme::current().primary), 0);
  refreshInfo();
  ui::addTimer(screen, refreshInfo, 1000);
}

std::vector<Entry> entries;  // what the rows stand for
std::vector<Entry> fresh;    // stay highlighted until the list is left

bool same(const Entry& a, const Entry& b) {
  return !strcmp(a.aircraft.hex, b.aircraft.hex) && a.aircraft.emergency() == b.aircraft.emergency();
}
bool isFresh(const Entry& e) {
  return std::any_of(fresh.begin(), fresh.end(), [&](const Entry& f) { return same(e, f); });
}

// The new ones first, then the nearest. What is shown here is not new any more.
void collect() {
  entries = list();
  for (const auto& e : entries) {
    if (!news.isNew(e.aircraft)) continue;
    news.opened(e.aircraft, millis());
    fresh.push_back(e);
  }
  std::stable_partition(entries.begin(), entries.end(), isFresh);
}

void updateList() {
  const auto now = list();
  const bool unchanged = now.size() == entries.size() && std::all_of(now.begin(), now.end(), [](const Entry& e) {
    return std::any_of(entries.begin(), entries.end(), [&](const Entry& x) { return same(e, x); });
  });
  if (!unchanged) ui::rebuild();
}

void buildList(lv_obj_t* screen) {
  ui::addHeader(screen, text::kEmergencies);
  lv_obj_t* rows = screens::addList(screen);
  collect();
  ui::addTimer(screen, updateList, 1000);
  if (entries.empty()) {
    lv_obj_t* label = lv_label_create(rows);
    lv_obj_set_width(label, lv_pct(100));
    lv_label_set_text(label, ::settings::emergencyNm() ? text::kNoEmergencies : text::kEmergenciesOff);
  }
  for (size_t i = 0; i < entries.size(); ++i) {
    const auto& e = entries[i];
    char buf[48];
    snprintf(buf, sizeof(buf), "%d  %s  %d NM", code(e.aircraft.emergency()), name(e.aircraft),
             int(lroundf(fromCenter(e).distance())));
    lv_obj_t* row = screens::addEntry(
        rows, LV_SYMBOL_WARNING, buf,
        [](lv_event_t* ev) {
          const size_t k = size_t(lv_event_get_user_data(ev));
          if (k >= entries.size()) return;
          shown = entries[k];
          ui::open(buildInfo);
        },
        reinterpret_cast<void*>(i));
    if (!isFresh(e)) continue;
    lv_obj_set_style_bg_color(row, lv_color_hex(theme::current().alert), 0);
    lv_obj_set_style_text_color(row, lv_color_white(), 0);
  }
}

}  // namespace

void begin(AdsbClient& c) {
  client = &c;
  applySettings();
}

void applySettings() { client->watchEmergencies(::settings::emergencyNm() > 0); }

Count count() {
  const uint32_t now = millis();
  for (const auto& e : client->emergencies()) news.active(e.aircraft, now);
  news.forgetOld(now);
  const auto all = list();
  return {int(all.size()), int(std::count_if(all.begin(), all.end(), [](const Entry& e) { return news.isNew(e.aircraft); }))};
}

std::vector<Brief> briefs() {
  std::vector<Brief> out;
  for (const auto& e : list()) {
    Brief b;
    b.code = code(e.aircraft.emergency());
    b.nm = int(lroundf(fromCenter(e).distance()));
    strlcpy(b.name, name(e.aircraft), sizeof(b.name));
    strlcpy(b.type, e.aircraft.type, sizeof(b.type));
    strlcpy(b.hex, e.aircraft.hex, sizeof(b.hex));
    out.push_back(b);
  }
  return out;
}

bool followOnMap(const char* hex) {
  for (const auto& e : list()) {
    if (strcmp(e.aircraft.hex, hex)) continue;
    news.opened(e.aircraft, millis());
    follow(e);
    ui::home();
    return true;
  }
  return false;
}

void openList() {
  fresh.clear();
  ui::open(buildList);
}

void open() {
  const auto all = list();
  if (all.empty()) return;
  if (all.size() > 1) {
    openList();
  } else {
    shown = all[0];
    news.opened(shown.aircraft, millis());
    ui::open(buildInfo);
  }
}

void formatSetting(char* out, size_t size) {
  const int nm = ::settings::emergencyNm();
  if (nm == 0) {
    snprintf(out, size, "%s: %s", text::kEmergencyAlerts, text::kOff);
  } else if (nm >= ::settings::kWorldwide) {
    snprintf(out, size, "%s: %s", text::kEmergencyAlerts, text::kWorldwide);
  } else {
    snprintf(out, size, "%s: %d NM", text::kEmergencyAlerts, nm);
  }
}

void settings(lv_obj_t* screen) {
  ui::addHeader(screen, text::kEmergencyDistance);
  screens::addNumberKey(screen, text::kDistanceHint,
                        [](const char* s, double& nm) {
                          return mcdu_entry::number(s, 10, ::settings::kMaxEmergencyNm, nm) == mcdu_entry::Result::Ok;
                        },
                        [](double nm) {
                          ::settings::setEmergencyNm(int(nm));
                          applySettings();
                        });
  lv_obj_t* rows = screens::addList(screen);
  lv_obj_t* hint = lv_label_create(rows);
  lv_obj_set_width(hint, lv_pct(100));
  lv_label_set_text(hint, text::kEmergencyHint);
  const int now = ::settings::emergencyNm();
  if (std::find(std::begin(::settings::kEmergencyChoices), std::end(::settings::kEmergencyChoices), now) ==
      std::end(::settings::kEmergencyChoices)) {  // typed
    char buf[24];
    snprintf(buf, sizeof(buf), text::kWithin, now);
    screens::addEntry(rows, LV_SYMBOL_OK, buf, [](lv_event_t*) { ui::back(); });
  }
  for (int nm : ::settings::kEmergencyChoices) {
    char buf[24];
    if (nm == 0) {
      snprintf(buf, sizeof(buf), "%s", text::kOff);
    } else if (nm >= ::settings::kWorldwide) {
      snprintf(buf, sizeof(buf), "%s", text::kWorldwide);
    } else {
      snprintf(buf, sizeof(buf), text::kWithin, nm);
    }
    screens::addEntry(
        rows, nm == ::settings::emergencyNm() ? LV_SYMBOL_OK : "", buf,
        [](lv_event_t* e) {
          ::settings::setEmergencyNm(int(intptr_t(lv_event_get_user_data(e))));
          applySettings();
          ui::back();
        },
        reinterpret_cast<void*>(intptr_t(nm)));
  }
}

}  // namespace emergency_view
