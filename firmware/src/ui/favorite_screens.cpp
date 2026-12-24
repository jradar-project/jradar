// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
#include "favorites.hpp"
#include "radar/coordinates.hpp"
#include "radar/map_layer.hpp"
#include "radar/view.hpp"
#include "ui/flight_search.hpp"
#include "ui/place_search.hpp"
#include "ui/plain.hpp"
#include "ui/screens.hpp"
#include "ui/text.hpp"
#include "ui/text_input.hpp"
#include "ui/theme.hpp"
#include "ui/ui.hpp"

namespace screens {
namespace {

using favorites::Kind;
using favorites::Traffic;
using favorites::View;

bool trafficTab = false;  // stays while the device is on
uint16_t openId = 0;      // entry shown by the detail screens
bool deleteAsked = false;
Aircraft toSave;          // aircraft for chooseKind()

uint16_t idOf(lv_event_t* e) { return uint16_t(uintptr_t(lv_event_get_user_data(e))); }
void* asData(uint16_t id) { return reinterpret_cast<void*>(uintptr_t(id)); }

// Asks for the name, then calls save(name).
void askName(const char* initial, std::function<void(const char*)> save) {
  ui::TextRequest r;
  r.title = text::kName;
  r.initial = initial;
  r.minLength = 1;
  r.maxLength = int(sizeof(View::name)) - 1;
  r.clearButton = true;
  r.onDone = [save](const String& s) {
    save(s.c_str());
    ui::rebuild();
  };
  ui::askText(std::move(r));
}

void saveTraffic(Kind kind) {
  Traffic t;
  t.kind = kind;
  snprintf(t.target, sizeof(t.target), "%s",
           kind == Kind::Flight ? toSave.callsign : toSave.registration);
  snprintf(t.name, sizeof(t.name), "%s", t.target);
  favorites::save(t);
  ui::back();
}

// Flight or aircraft?
void chooseKind(lv_obj_t* screen) {
  ui::addHeader(screen, text::kSaveTraffic);
  lv_obj_t* list = addList(screen);
  char buf[48];
  if (toSave.callsign[0]) {
    snprintf(buf, sizeof(buf), text::kThisFlight, toSave.callsign);
    addEntry(list, LV_SYMBOL_GPS, buf, [](lv_event_t*) { saveTraffic(Kind::Flight); });
  }
  if (toSave.registration[0]) {
    snprintf(buf, sizeof(buf), text::kThisAircraft, toSave.registration);
    addEntry(list, LV_SYMBOL_GPS, buf, [](lv_event_t*) { saveTraffic(Kind::Aircraft); });
  }
}

void onAdd(lv_event_t*) {
  if (trafficTab) {
    if (const auto* followed = view::followed()) {
      toSave = followed->aircraft;
      ui::open(chooseKind);
    } else {
      flight_search::ask();
    }
    return;
  }
  const auto now = view::active();
  char name[40];
  snprintf(name, sizeof(name), "%s", now.centerName()[0] ? now.centerName() : map_layer::airportAt(now.lat, now.lon));
  if (!name[0]) coordinates::formatMinutes(name, sizeof(name), now.lat, now.lon);
  askName(name, [now](const char* s) {
    View v;
    snprintf(v.name, sizeof(v.name), "%s", s);
    v.set(now, settings::rings());
    favorites::save(v);
  });
}

lv_obj_t* addWide(lv_obj_t* screen, const char* label, int column, int row, int width,
                  lv_event_cb_t cb) {
  lv_obj_t* b = ui::addButton(screen, label, cb);
  lv_obj_set_size(b, width, 44);
  lv_obj_align(b, LV_ALIGN_TOP_LEFT, 6 + column * 157, 92 + row * 49);
  return b;
}

void addInfo(lv_obj_t* screen, const char* s) {
  lv_obj_t* info = lv_label_create(screen);
  lv_label_set_text(info, s);
  lv_obj_set_style_text_color(info, lv_color_hex(theme::current().textMuted), 0);
  lv_obj_align(info, LV_ALIGN_TOP_LEFT, 10, ui::kHeaderHeight + 4);
}

// The second tap deletes. "remove" gets the id.
template <bool (*Remove)(uint16_t)>
void onDelete(lv_event_t*) {
  if (!deleteAsked) {
    deleteAsked = true;
    ui::rebuild();
    return;
  }
  Remove(openId);
  ui::back();
}

void viewDetail(lv_obj_t* screen) {
  const View* v = favorites::findView(openId);
  ui::addHeader(screen, v ? ui::plain(v->name).c_str() : text::kFavorites);
  if (!v) return;  // deleted meanwhile, for example in the browser
  char where[40], range[48], buf[120];
  coordinates::formatMinutes(where, sizeof(where), v->lat, v->lon);
  formatBand(range, sizeof(range), v->radar());
  char radius[16];
  formatRange(radius, sizeof(radius), v->rangeNm);
  snprintf(buf, sizeof(buf), "%s,  %s\n%s", where, radius, range);
  addInfo(screen, buf);

  lv_obj_t* show = addWide(screen, text::kShow, 0, 0, 308, [](lv_event_t*) {
    if (const View* x = favorites::findView(openId)) flight_search::show(*x);
  });
  lv_obj_set_style_bg_color(show, lv_color_hex(theme::current().primary), 0);
  addWide(screen, text::kReplace, 0, 1, 308, [](lv_event_t*) {
    const View* old = favorites::findView(openId);
    if (!old) return;
    View x = *old;
    x.set(view::active(), settings::rings());
    favorites::save(x);
    ui::rebuild();
  });
  addWide(screen, text::kRename, 0, 2, 151, [](lv_event_t*) {
    const View* x = favorites::findView(openId);
    if (!x) return;
    askName(x->name, [v = *x](const char* s) mutable {
      snprintf(v.name, sizeof(v.name), "%s", s);
      favorites::save(v);
    });
  });
  addWide(screen, deleteAsked ? text::kReallyDelete : text::kDelete, 1, 2, 151,
          onDelete<favorites::removeView>);
}

void trafficDetail(lv_obj_t* screen) {
  const Traffic* t = favorites::findTraffic(openId);
  ui::addHeader(screen, t ? ui::plain(t->name).c_str() : text::kFavorites);
  if (!t) return;
  char buf[48];
  snprintf(buf, sizeof(buf), t->kind == Kind::Flight ? text::kThisFlight : text::kThisAircraft,
           t->target);
  addInfo(screen, buf);

  lv_obj_t* show = addWide(screen, text::kFindAndFollow, 0, 0, 308, [](lv_event_t*) {
    if (const Traffic* x = favorites::findTraffic(openId)) flight_search::show(*x);
  });
  lv_obj_set_style_bg_color(show, lv_color_hex(theme::current().primary), 0);
  snprintf(buf, sizeof(buf), text::kMarked, t->marked ? text::kOn : text::kOff);
  addWide(screen, buf, 0, 1, 308, [](lv_event_t*) {
    const Traffic* old = favorites::findTraffic(openId);
    if (!old) return;
    Traffic x = *old;
    x.marked = !x.marked;
    favorites::save(x);
    ui::rebuild();
  });
  addWide(screen, text::kRename, 0, 2, 151, [](lv_event_t*) {
    const Traffic* x = favorites::findTraffic(openId);
    if (!x) return;
    askName(x->name, [t = *x](const char* s) mutable {
      snprintf(t.name, sizeof(t.name), "%s", s);
      favorites::save(t);
    });
  });
  addWide(screen, deleteAsked ? text::kReallyDelete : text::kDelete, 1, 2, 151,
          onDelete<favorites::removeTraffic>);
}

// One entry with a second button for its details.
void addRow(lv_obj_t* list, const char* icon, const char* name, uint16_t id, lv_event_cb_t onShow,
            lv_event_cb_t onEdit) {
  lv_obj_t* row = lv_obj_create(list);
  lv_obj_remove_style_all(row);
  lv_obj_set_size(row, lv_pct(100), 44);
  lv_obj_set_scrollable(row, false);
  lv_obj_t* b = addEntry(row, icon, ui::plain(name).c_str(), onShow, asData(id));
  lv_obj_set_width(b, 246);
  lv_obj_set_width(lv_obj_get_child(b, 1), 184);
  lv_obj_t* edit = lv_button_create(row);
  lv_obj_set_size(edit, 54, 44);
  lv_obj_align(edit, LV_ALIGN_RIGHT_MID, 0, 0);
  lv_obj_t* label = lv_label_create(edit);
  lv_label_set_text(label, LV_SYMBOL_EDIT);
  lv_obj_center(label);
  lv_obj_add_event_cb(edit, onEdit, LV_EVENT_CLICKED, asData(id));
}

void addTab(lv_obj_t* screen, const char* label, int x, bool active, lv_event_cb_t cb) {
  lv_obj_t* b = ui::addButton(screen, label, cb);
  lv_obj_set_size(b, 98, ui::kHeaderHeight);
  lv_obj_align(b, LV_ALIGN_TOP_LEFT, x, 0);
  if (active) lv_obj_set_style_bg_color(b, lv_color_hex(theme::current().primary), 0);
}

void addHint(lv_obj_t* list, const char* s) {
  lv_obj_t* label = lv_label_create(list);
  lv_obj_set_width(label, lv_pct(100));
  lv_label_set_text(label, s);
}

template <void (*Detail)(lv_obj_t*)>
void openDetail(lv_event_t* e) {
  openId = idOf(e);
  deleteAsked = false;
  ui::open(Detail);
}

}  // namespace

void saveAircraft(const Aircraft& a) {
  if (const auto* known = favorites::match(a.callsign, a.registration)) {
    openId = known->id;
    deleteAsked = false;
    ui::open(trafficDetail);
  } else if (favorites::traffic().size() < favorites::kMax) {
    toSave = a;
    ui::open(chooseKind);
  }
}

void favoriteList(lv_obj_t* screen) {
  ui::addHeader(screen, "");
  addTab(screen, text::kViews, 61, !trafficTab, [](lv_event_t*) {
    trafficTab = false;
    ui::rebuild();
  });
  addTab(screen, text::kTraffic, 161, trafficTab, [](lv_event_t*) {
    trafficTab = true;
    ui::rebuild();
  });
  const size_t count = trafficTab ? favorites::traffic().size() : favorites::views().size();
  if (count < favorites::kMax) {
    lv_obj_t* add = ui::addButton(screen, LV_SYMBOL_PLUS, onAdd);
    lv_obj_set_size(add, 56, ui::kHeaderHeight);
    lv_obj_align(add, LV_ALIGN_TOP_RIGHT, 0, 0);
  }
  lv_obj_t* list = addList(screen);
  if (!trafficTab) {
    if (place_search::available()) {
      addEntry(list, LV_SYMBOL_KEYBOARD, text::kSearchPlace, [](lv_event_t*) { place_search::ask(false); });
    }
    if (!count) addHint(list, text::kNoViews);
    for (const auto& v : favorites::views()) {
      addRow(list, LV_SYMBOL_HOME, v.name, v.id,
             [](lv_event_t* e) {
               if (const View* x = favorites::findView(idOf(e))) flight_search::show(*x);
             },
             openDetail<viewDetail>);
    }
    return;
  }
  addEntry(list, LV_SYMBOL_KEYBOARD, text::kSearchFlight,
           [](lv_event_t*) { flight_search::ask(); });
  char buf[48];
  snprintf(buf, sizeof(buf), text::kOnlyTraffic,
           settings::trafficOnly() ? text::kOn : text::kOff);
  addEntry(list, LV_SYMBOL_EYE_OPEN, buf, [](lv_event_t*) {
    settings::setTrafficOnly(!settings::trafficOnly());
    ui::rebuild();
  });
  if (!count) addHint(list, text::kNoTraffic);
  for (const auto& t : favorites::traffic()) {
    addRow(list, t.marked ? LV_SYMBOL_GPS : LV_SYMBOL_EYE_CLOSE, t.name, t.id,
           [](lv_event_t* e) {
             if (const Traffic* x = favorites::findTraffic(idOf(e))) flight_search::show(*x);
           },
           openDetail<trafficDetail>);
  }
}

}  // namespace screens
