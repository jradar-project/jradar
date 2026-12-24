// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
#include "ui/flight_search.hpp"

#include "radar/view.hpp"
#include "radar/flight_number.hpp"
#include "ui/plain.hpp"
#include "ui/screens.hpp"
#include "ui/text.hpp"
#include "ui/text_input.hpp"
#include "ui/theme.hpp"
#include "ui/ui.hpp"

namespace flight_search {
namespace {

AdsbClient* client = nullptr;
std::string title;
settings::Radar wantedView;
bool direct = false;
uint32_t id = 0;
AdsbClient::LookupResult result;
std::vector<uint16_t> matchingViews, matchingTraffic;  // favorites that contain the text
lv_obj_t* status = nullptr;
lv_obj_t* list = nullptr;

void choose(size_t i) {
  if (i >= result.found.size()) return;
  view::follow(result.found[i], result.receivedMs, false, wantedView);
  ui::home();
}

void showResult() {
  const char* s = result.running         ? text::kSearching
                  : result.failed        ? text::kNoAnswer
                  : result.found.empty() ? text::kNotInTheAir
                                         : text::kChoose;
  lv_label_set_text(status, s);
  lv_obj_clean(list);
  for (uint16_t f : matchingTraffic) {
    const auto* t = favorites::findTraffic(f);
    if (!t) continue;
    screens::addEntry(
        list, LV_SYMBOL_LIST, ui::plain(t->name).c_str(),
        [](lv_event_t* e) {
          const auto* x = favorites::findTraffic(uintptr_t(lv_event_get_user_data(e)));
          if (x) show(*x);
        },
        reinterpret_cast<void*>(uintptr_t(f)));
  }
  for (uint16_t f : matchingViews) {
    const auto* v = favorites::findView(f);
    if (!v) continue;
    screens::addEntry(
        list, LV_SYMBOL_HOME, ui::plain(v->name).c_str(),
        [](lv_event_t* e) {
          const auto* x = favorites::findView(uintptr_t(lv_event_get_user_data(e)));
          if (x) show(*x);
        },
        reinterpret_cast<void*>(uintptr_t(f)));
  }
  for (size_t i = 0; i < result.found.size(); ++i) {
    const auto& a = result.found[i];
    char buf[48];
    snprintf(buf, sizeof(buf), "%s  %s  %s", a.callsign, a.registration, a.type);
    screens::addEntry(
        list, LV_SYMBOL_GPS, buf,
        [](lv_event_t* e) { choose(size_t(lv_event_get_user_data(e))); },
        reinterpret_cast<void*>(i));
  }
}

void check() {
  if (!result.running) return;
  auto r = client->lookupResult(AdsbClient::Search);
  if (r.id != id || r.running) return;
  result = std::move(r);
  if (direct && result.found.size() == 1) {
    choose(0);
  } else {
    showResult();
  }
}

void build(lv_obj_t* screen) {
  ui::addHeader(screen, title.c_str());
  status = lv_label_create(screen);
  lv_obj_set_width(status, kScreenW - 20);
  lv_obj_align(status, LV_ALIGN_TOP_LEFT, 10, ui::kHeaderHeight + 8);
  list = screens::addList(screen);
  lv_obj_set_height(list, kScreenH - ui::kHeaderHeight - 48);
  showResult();
  ui::addTimer(screen, check, 200);
}

}  // namespace

void begin(AdsbClient& c) { client = &c; }

void open(const char* t, std::vector<AdsbClient::Lookup> lookups, const settings::Radar& view,
          bool d) {
  title = ui::plain(t);
  matchingViews.clear();
  matchingTraffic.clear();
  wantedView = view;
  direct = d;
  id = client->lookUp(AdsbClient::Search, std::move(lookups));
  result = {};
  result.running = true;
  ui::open(build);
}

std::vector<AdsbClient::Lookup> lookupsFor(const char* text) {
  std::vector<AdsbClient::Lookup> out;
  for (const auto& g : flight_number::guesses(text)) {
    AdsbClient::Lookup l;
    l.kind = g.registration ? AdsbClient::Lookup::Registration : AdsbClient::Lookup::Callsign;
    snprintf(l.text, sizeof(l.text), "%s", g.text.c_str());
    out.push_back(l);
  }
  return out;
}

void ask() {
  ui::TextRequest r;
  r.title = text::kSearchHint;
  r.minLength = 2;
  r.maxLength = 12;
  r.upperCase = true;
  r.clearButton = true;
  r.check = [](const String& s) {
    return lookupsFor(s.c_str()).empty() ? text::kSearchExample : nullptr;
  };
  r.onDone = [](const String& s) {
    open(s.c_str(), lookupsFor(s.c_str()), view::active(), false);
    const std::string wanted = flight_number::normalize(s.c_str());
    auto contains = [&wanted](const char* text) {
      std::string t = ui::plain(text);
      for (auto& c : t) c = char(toupper((unsigned char)c));
      return t.find(wanted) != std::string::npos;
    };
    for (const auto& v : favorites::views()) {
      if (contains(v.name)) matchingViews.push_back(v.id);
    }
    for (const auto& t : favorites::traffic()) {
      if (contains(t.name) || contains(t.target)) matchingTraffic.push_back(t.id);
    }
    showResult();
  };
  ui::askText(std::move(r));
}

void show(const favorites::View& v) {
  settings::setRings(v.rings());
  view::setRegular(v.radar());
  ui::home();
}

void show(const favorites::Traffic& t) {
  AdsbClient::Lookup l;
  l.kind = t.kind == favorites::Kind::Flight ? AdsbClient::Lookup::Callsign
                                             : AdsbClient::Lookup::Registration;
  snprintf(l.text, sizeof(l.text), "%s", t.target);
  open(t.name, {l}, view::active(), true);
}

}  // namespace flight_search
