// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
#include "ui/place_search.hpp"

#include <algorithm>
#include <vector>

#include "radar/coordinates.hpp"
#include "radar/map_layer.hpp"
#include "radar/view.hpp"
#include "ui/plain.hpp"
#include "ui/screens.hpp"
#include "ui/text.hpp"
#include "ui/text_input.hpp"
#include "ui/ui.hpp"

namespace place_search {
namespace {

constexpr int kMaxFound = 8;
bool forCenter = false;
void (*leave)() = ui::home;
std::string wanted;                       // text of the list
std::vector<map_layer::Found> found;

void search(const char* text) {
  found.resize(kMaxFound);
  found.resize(map_layer::find(ui::plain(text).c_str(), found.data(), kMaxFound));
}

void show(float lat, float lon, const char* name) {
  if (forCenter) {
    auto c = settings::radar();
    c.setCenter(lat, lon, name);
    view::setRegular(c);
  } else {
    if (view::followed()) view::backToRegular();
    view::moveTo(lat, lon, name);
  }
  leave();
}

void choose(size_t i) {
  if (i >= found.size()) return;
  const map_layer::Found f = found[i];
  found.clear();
  found.shrink_to_fit();
  show(f.lat, f.lon, f.title);
}

void results(lv_obj_t* screen) {
  ui::addHeader(screen, wanted.c_str());
  lv_obj_t* list = screens::addList(screen);
  for (size_t i = 0; i < found.size(); ++i) {
    char buf[80];
    snprintf(buf, sizeof(buf), "%s\n%s", found[i].title, found[i].detail);
    lv_obj_t* entry = screens::addEntry(
        list, found[i].airport ? LV_SYMBOL_GPS : LV_SYMBOL_HOME, buf,
        [](lv_event_t* e) { choose(size_t(lv_event_get_user_data(e))); }, reinterpret_cast<void*>(i));
    lv_obj_t* label = lv_obj_get_child(entry, 1);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_14, 0);
    lv_obj_set_height(label, 36);
  }
}

const char* coordinateError(coordinates::Result r) {
  using R = coordinates::Result;
  switch (r) {
    case R::Ok: return nullptr;
    case R::LongitudeMissing: return text::kCoordLongitude;
    case R::LatDigits: return text::kCoordLatDigits;
    case R::LonDigits: return text::kCoordLonDigits;
    case R::Minutes: return text::kCoordMinutes;
    case R::Range: return text::kCoordRange;
    default: return text::kCoordExample;
  }
}

// Shows the other notation, so that a mix-up is noticed while typing.
String previewOf(const String& s) {
  if (s.isEmpty()) return "";
  coordinates::Position at;
  const auto result = coordinates::parse(s.c_str(), at);
  if (result != coordinates::Result::Ok) return coordinateError(result);
  char out[40] = "= ";
  (at.letters ? coordinates::formatDecimal : coordinates::formatMinutes)(out + 2, sizeof(out) - 2, at.lat, at.lon);
  return out;
}

bool isCoordinate(const String& s) {
  return !available() || std::any_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; });
}

}  // namespace

bool available() { return map_layer::canFind(); }

void ask(bool asCenter, void (*after)()) {
  forCenter = asCenter;
  leave = after;
  found.clear();
  const auto& now = settings::radar();
  ui::TextRequest r;
  r.maxLength = 30;
  r.minLength = 2;
  r.clearButton = true;
  r.upperCase = true;
  r.places = available();
  // The keyboard of the last entry. A name is usually replaced as a whole. In the first setup
  // there was none yet.
  r.coordinates = !available() || (asCenter && after == ui::home && !now.centerName()[0]);
  if (asCenter && r.coordinates) {
    char buf[40];
    coordinates::formatMinutes(buf, sizeof(buf), now.lat, now.lon);
    r.initial = buf;
  }
  r.title = available() ? text::kPlaceHint : text::kCenter;
  r.preview = previewOf;
  r.suggest = [](const String& s) {
    std::vector<std::string> out;
    if (s.length() < 2) {
      found.clear();
      return out;
    }
    search(s.c_str());
    for (const auto& f : found) out.push_back(std::string(f.title) + "\n" + f.detail);
    return out;
  };
  r.onSuggestion = choose;
  r.check = [](const String& s) -> const char* {
    if (isCoordinate(s)) {
      coordinates::Position at;
      return coordinateError(coordinates::parse(s.c_str(), at));
    }
    search(s.c_str());  // the last letters may not have been searched yet
    return found.empty() ? text::kNoPlace : nullptr;
  };
  r.onDone = [initial = r.initial](const String& s) {
    if (isCoordinate(s)) {
      // Minutes are rounded: without a change keep the exact position.
      coordinates::Position at;
      if (s != initial && coordinates::parse(s.c_str(), at) == coordinates::Result::Ok) show(at.lat, at.lon, "");
      return;
    }
    // The complete list with the full names.
    wanted = ui::plain(s.c_str());
    ui::open(results);  // even a single one: it may not be the one that was meant
  };
  ui::askText(std::move(r));
}

}  // namespace place_search
