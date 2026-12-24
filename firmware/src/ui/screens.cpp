// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
#include "ui/screens.hpp"

#include "board/sd_card.hpp"
#include "board/sd_writer.hpp"
#include "settings.hpp"
#include "radar/aircraft.hpp"
#include "radar/coordinates.hpp"
#include "radar/map_layer.hpp"
#include "radar/mcdu_entry.hpp"
#include "radar/route_info.hpp"
#include "radar/view.hpp"
#include "ui/emergency_view.hpp"
#include "ui/first_setup.hpp"
#include "ui/mcdu.hpp"
#include "ui/palette.hpp"
#include "ui/place_search.hpp"
#include "ui/plain.hpp"
#include "ui/radar_view.hpp"
#include "ui/text.hpp"
#include "ui/text_input.hpp"
#include "ui/theme.hpp"
#include "ui/ui.hpp"
#include "ui/update_screen.hpp"
#include "update/updater.hpp"
#include "version.hpp"

namespace screens {

// Scrollable column below the header.
lv_obj_t* addList(lv_obj_t* screen) {
  lv_obj_t* list = lv_obj_create(screen);
  lv_obj_set_size(list, kScreenW, kScreenH - ui::kHeaderHeight - 4);
  lv_obj_align(list, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_set_style_bg_opa(list, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(list, 0, 0);
  lv_obj_set_style_radius(list, 0, 0);
  lv_obj_set_style_pad_all(list, 6, 0);
  lv_obj_set_style_pad_row(list, 6, 0);
  lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
  return list;
}

lv_obj_t* addEntry(lv_obj_t* list, const char* icon, const char* text,
                   lv_event_cb_t onClick, void* userData) {
  lv_obj_t* b = lv_button_create(list);
  lv_obj_set_size(b, lv_pct(100), 44);
  lv_obj_t* iconLabel = lv_label_create(b);
  lv_label_set_text(iconLabel, icon);
  lv_obj_align(iconLabel, LV_ALIGN_LEFT_MID, 0, 0);
  lv_obj_t* label = lv_label_create(b);
  lv_label_set_text(label, text);
  lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_size(label, 230, 20);
  lv_obj_align(label, LV_ALIGN_LEFT_MID, 30, 0);
  lv_obj_add_event_cb(b, onClick, LV_EVENT_CLICKED, userData);
  return b;
}

namespace {
struct NumberKey {
  const char* hint;
  ReadNumber read;
  UseNumber use;
  bool whole;  // without a decimal point
  int digits;
} numberKey;

void askNumber(bool leaveTable) {
  ui::TextRequest r;
  r.title = numberKey.hint;
  r.clearButton = true;
  (numberKey.whole ? r.wholeNumber : r.number) = true;
  r.minLength = 1;
  r.maxLength = numberKey.digits;
  r.check = [](const String& s) -> const char* {
    double value;
    return numberKey.read(s.c_str(), value) ? nullptr : numberKey.hint;
  };
  r.onDone = [leaveTable](const String& s) {
    double value;
    if (!numberKey.read(s.c_str(), value)) return;
    numberKey.use(value);
    if (leaveTable) ui::back();
  };
  ui::askText(std::move(r));
}
}  // namespace

void addNumberKey(lv_obj_t* screen, const char* hint, ReadNumber read, UseNumber use, bool whole, int digits) {
  numberKey = {hint, read, use, whole, digits};
  lv_obj_t* b = ui::addButton(screen, LV_SYMBOL_KEYBOARD, [](lv_event_t*) { askNumber(true); });
  lv_obj_set_size(b, 56, ui::kHeaderHeight);
  lv_obj_align(b, LV_ALIGN_TOP_RIGHT, 0, 0);
}

void formatFl(char* out, size_t size, int fl) { band::format(out, size, fl); }

void formatRange(char* out, size_t size, float nm) {
  snprintf(out, size, nm == floorf(nm) ? "%.0f NM" : "%.1f NM", nm);
}

void formatBand(char* out, size_t size, const settings::Radar& r) {
  if (band::all(r.minFl, r.maxFl)) {
    snprintf(out, size, "%s: %s", text::kAltitude, text::kAltitudeAll);
    return;
  }
  char from[16], to[16];
  formatFl(from, sizeof(from), r.minFl);
  formatFl(to, sizeof(to), r.maxFl);
  snprintf(out, size, "%s: %s - %s", text::kAltitude, from, to);
  if (r.minFl >= band::kUnlimited) snprintf(out, size, "%s: %s %s", text::kAltitude, from, text::kOnly);
  if (r.maxFl == band::kGround) snprintf(out, size, "%s: %s", text::kAltitude, text::kOnlyGround);
}

namespace {

void colors(lv_obj_t* screen);

WifiManager* net = nullptr;
WebInterface* web = nullptr;

// A cross with a circle: the fonts have no such symbol.
void drawCrosshair(lv_event_t* e) {
  lv_layer_t* layer = lv_event_get_layer(e);
  lv_area_t area;
  lv_obj_get_coords(lv_event_get_current_target_obj(e), &area);
  const int x = (area.x1 + area.x2) / 2, y = (area.y1 + area.y2) / 2;
  const lv_color_t color = lv_color_hex(theme::current().text);
  lv_draw_rect_dsc_t circle;
  lv_draw_rect_dsc_init(&circle);
  circle.radius = LV_RADIUS_CIRCLE;
  circle.bg_opa = LV_OPA_TRANSP;
  circle.border_width = 2;
  circle.border_color = color;
  const lv_area_t around = {x - 8, y - 8, x + 8, y + 8};
  lv_draw_rect(layer, &circle, &around);
  lv_draw_rect_dsc_t bar;
  lv_draw_rect_dsc_init(&bar);
  bar.bg_color = color;
  for (const lv_area_t& a : {lv_area_t{x - 13, y, x - 4, y + 1}, lv_area_t{x + 4, y, x + 13, y + 1},
                             lv_area_t{x, y - 13, x + 1, y - 4}, lv_area_t{x, y + 4, x + 1, y + 13}}) {
    lv_draw_rect(layer, &bar, &a);
  }
}

// The entry changes the center, the button beside it only goes back there.
void addCenterRow(lv_obj_t* list, const char* label) {
  lv_obj_t* row = lv_obj_create(list);
  lv_obj_remove_style_all(row);
  lv_obj_set_size(row, lv_pct(100), 44);
  lv_obj_set_scrollable(row, false);
  lv_obj_t* entry = addEntry(row, LV_SYMBOL_GPS, label, [](lv_event_t*) { place_search::ask(true); });
  lv_obj_set_width(entry, 246);
  lv_obj_t* text = lv_obj_get_child(entry, 1);
  lv_obj_set_style_text_font(text, &lv_font_montserrat_14, 0);
  lv_obj_set_size(text, 184, 36);
  lv_obj_t* back = lv_button_create(row);
  lv_obj_set_size(back, 54, 44);
  lv_obj_align(back, LV_ALIGN_RIGHT_MID, 0, 0);
  lv_obj_add_event_cb(back, drawCrosshair, LV_EVENT_DRAW_MAIN_END, nullptr);
  lv_obj_add_event_cb(back, [](lv_event_t*) {
    view::backToRegular();
    ui::home();
  }, LV_EVENT_CLICKED, nullptr);
}

void setWifiStatus(lv_obj_t* label) {
  using S = WifiManager::State;
  const char* format = text::kNoNetwork;
  switch (net->state()) {
    case S::NoNetwork: break;
    case S::Connecting: format = text::kConnecting; break;
    case S::Connected: format = text::kConnected; break;
    case S::NotFound: format = text::kNotFound; break;
    case S::WrongPassword: format = text::kWrongPassword; break;
    case S::Failed: format = text::kFailed; break;
  }
  char buf[96];
  snprintf(buf, sizeof(buf), format, ui::plain(net->ssid().c_str()).c_str());
  lv_label_set_text(label, buf);
}

// Details of the connected network.
void wifiDetails(lv_obj_t* screen) {
  ui::addHeader(screen, text::kWifi);
  lv_obj_t* list = addList(screen);
  lv_obj_t* label = lv_label_create(list);
  lv_label_set_text_fmt(label, "%s\n%s\n%d dBm", net->ssid().c_str(),
                        net->ip().c_str(), net->rssi());
  lv_obj_set_width(label, lv_pct(100));
  addEntry(list, LV_SYMBOL_TRASH, text::kForget, [](lv_event_t*) {
    net->forget();
    ui::back();
  });
}

void onNetwork(lv_event_t* e) {
  const size_t i = size_t(lv_event_get_user_data(e));
  if (i >= net->networks().size()) return;
  const WifiNetwork n = net->networks()[i];
  if (net->state() == WifiManager::State::Connected && n.ssid == net->ssid()) {
    ui::open(wifiDetails);
  } else if (!n.secured) {
    net->connect(n.ssid, "");
  } else {
    ui::TextRequest r;
    r.title = text::kPassword;
    r.minLength = 8;
    r.maxLength = 63;
    r.password = true;
    r.onDone = [ssid = n.ssid](const String& password) { net->connect(ssid, password); };
    ui::askText(std::move(r));
  }
}

struct WifiView {
  lv_obj_t* status;
  lv_obj_t* list;
  uint32_t revision;
  bool connected;  // was already
};
WifiView wifiView;

void updateWifiView() {
  wifiView.revision = net->revision();
  setWifiStatus(wifiView.status);
  lv_obj_clean(wifiView.list);
  if (net->scanning() || net->networks().empty()) {
    lv_obj_t* label = lv_label_create(wifiView.list);
    lv_label_set_text(label, net->scanning() ? text::kScanning : text::kNoNetworks);
    return;
  }
  const auto& networks = net->networks();
  for (size_t i = 0; i < networks.size(); ++i) {
    const bool active = net->state() == WifiManager::State::Connected &&
                        networks[i].ssid == net->ssid();
    lv_obj_t* b = addEntry(wifiView.list, active ? LV_SYMBOL_OK : LV_SYMBOL_WIFI,
                           ui::plain(networks[i].ssid.c_str()).c_str(), onNetwork,
                           reinterpret_cast<void*>(i));
    // A weak signal is shown by a paler icon.
    const int opacity = constrain(map(networks[i].rssi, -90, -55, 80, 255), 80, 255);
    lv_obj_set_style_text_opa(lv_obj_get_child(b, 0), lv_opa_t(opacity), 0);
  }
}

}  // namespace

void refreshAfterChange() {
  for (ui::ScreenBuilder s : {radar_view::build, screens::settings, altitude, favoriteList, colors}) {
    if (ui::showing(s)) {
      ui::rebuild();
      return;
    }
  }
}

void begin(WifiManager& wifi, WebInterface& w) {
  net = &wifi;
  web = &w;
  mcdu::begin(wifi, w);
}

void wifi(lv_obj_t* screen) {
  ui::addHeader(screen, text::kWifi);
  lv_obj_t* b = ui::addButton(screen, LV_SYMBOL_REFRESH,
                              [](lv_event_t*) { net->startScan(); });
  lv_obj_set_size(b, 56, ui::kHeaderHeight);
  lv_obj_align(b, LV_ALIGN_TOP_RIGHT, 0, 0);

  wifiView.status = lv_label_create(screen);
  lv_label_set_long_mode(wifiView.status, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_size(wifiView.status, kScreenW - 16, 20);
  lv_obj_set_style_text_color(wifiView.status,
                              lv_color_hex(theme::current().textMuted), 0);
  lv_obj_align(wifiView.status, LV_ALIGN_TOP_LEFT, 8, ui::kHeaderHeight + 4);
  wifiView.list = addList(screen);
  lv_obj_set_height(wifiView.list, kScreenH - ui::kHeaderHeight - 26);

  wifiView.connected = net->state() == WifiManager::State::Connected;
  if (net->networks().empty()) net->startScan();
  updateWifiView();
  ui::addTimer(
      screen,
      [] {
        if (wifiView.revision == net->revision()) return;
        updateWifiView();
        const bool before = wifiView.connected;
        wifiView.connected = net->state() == WifiManager::State::Connected;
        if (wifiView.connected && !before) first_setup::networkFound();
      },
      200);
}

namespace {

enum Tab { kMapTab, kTrafficTab, kVisualTab, kSystemTab, kTabs };
int settingsTab = kMapTab;  // stays while the device is on
bool restartAsked = false;
bool resetAgain = false;  // the page of the reset is built again for its last question

// An entry that switches something on and off. Only its text changes, so the
// list keeps its position.
template <bool (*Get)(), void (*Set)(bool)>
void addSwitch(lv_obj_t* list, const char* icon, const char* format) {
  char buf[48];
  snprintf(buf, sizeof(buf), format, Get() ? text::kOn : text::kOff);
  addEntry(
      list, icon, buf,
      [](lv_event_t* e) {
        Set(!Get());
        lv_label_set_text_fmt(lv_obj_get_child(lv_event_get_current_target_obj(e), 1),
                              static_cast<const char*>(lv_event_get_user_data(e)),
                              Get() ? text::kOn : text::kOff);
      },
      const_cast<char*>(format));
}

const char* modeName(map_layer::Mode m) {
  return m == map_layer::Mode::Auto ? text::kAuto : m == map_layer::Mode::On ? text::kOn : text::kOff;
}

void layers(lv_obj_t* screen) {
  ui::addHeader(screen, text::kLayers);
  lv_obj_t* list = addList(screen);
  for (int i = 0; i < map_layer::kLayers; ++i) {
    char buf[40];
    snprintf(buf, sizeof(buf), "%s: %s", text::kLayerNames[i], modeName(map_layer::mode(map_layer::Layer(i))));
    addEntry(
        list, LV_SYMBOL_EYE_OPEN, buf,
        [](lv_event_t* e) {
          const auto l = map_layer::Layer(intptr_t(lv_event_get_user_data(e)));
          map_layer::setMode(l, map_layer::Mode((int(map_layer::mode(l)) + 1) % 3));
          lv_label_set_text_fmt(lv_obj_get_child(lv_event_get_current_target_obj(e), 1), "%s: %s",
                                text::kLayerNames[l], modeName(map_layer::mode(l)));
        },
        reinterpret_cast<void*>(intptr_t(i)));
  }
}

// All colors at once, the choice is visible in a small radar.
bool colorsOfRings = false;
int chosenColor() {
  const int c = colorsOfRings ? ::settings::ringColor() : ::settings::aircraftColor();
  return palette::valid(c) ? c : 0;
}
void chooseColor(int choice) {
  if (colorsOfRings) ::settings::setRingColor(choice);
  else ::settings::setAircraftColor(choice);
  ui::rebuild();
}

// One object that draws all fields: as 16 buttons they would need 8 KB.
constexpr int kColorW = 52, kColorH = 48, kColorGap = 4;
void drawColors(lv_event_t* e) {
  lv_layer_t* layer = lv_event_get_layer(e);
  lv_area_t area;
  lv_obj_get_coords(lv_event_get_target_obj(e), &area);
  const Theme& t = theme::current();
  for (int i = 0; i < palette::kCount; ++i) {
    const int x = area.x1 + i % 4 * kColorW, y = area.y1 + i / 4 * kColorH;
    const lv_area_t field = {x, y, x + kColorW - kColorGap - 1, y + kColorH - kColorGap - 1};
    if (field.y1 > layer->_clip_area.y2 || field.y2 < layer->_clip_area.y1) continue;
    const lv_color_t color = lv_color_hex(colorsOfRings ? palette::ring(i + 1, t.dark, t.background)
                                                        : palette::color(i + 1, t.dark));
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.radius = 6;
    d.bg_color = color;
    const bool chosen = i + 1 == chosenColor();
    if (chosen) {
      d.border_width = 3;
      d.border_color = lv_color_hex(t.text);
    }
    lv_draw_rect(layer, &d, &field);
    if (!chosen) continue;
    lv_draw_label_dsc_t l;
    lv_draw_label_dsc_init(&l);
    l.text = LV_SYMBOL_OK;
    l.align = LV_TEXT_ALIGN_CENTER;
    l.color = lv_color_brightness(color) > 120 ? lv_color_black() : lv_color_white();
    const lv_area_t middle = {field.x1, field.y1 + 13, field.x2, field.y2};
    lv_draw_label(layer, &l, &middle);
  }
}
void tapColors(lv_event_t* e) {
  lv_area_t area;
  lv_obj_get_coords(lv_event_get_target_obj(e), &area);
  lv_point_t at;
  lv_indev_get_point(lv_indev_active(), &at);
  const int column = (at.x - area.x1) / kColorW, row = (at.y - area.y1) / kColorH;
  if (column >= 0 && column < 4 && row >= 0 && row < 4) chooseColor(row * 4 + column + 1);
}

void colors(lv_obj_t* screen) {
  const Theme& t = theme::current();
  ui::addHeader(screen, "");
  for (int i = 0; i < 2; ++i) {
    lv_obj_t* b = ui::addButton(
        screen, i ? text::kColorRings : text::kColorAircraft,
        [](lv_event_t* e) {
          colorsOfRings = lv_event_get_user_data(e) != nullptr;
          ui::rebuild();
        },
        reinterpret_cast<void*>(intptr_t(i)));
    lv_obj_set_size(b, 126, ui::kHeaderHeight);
    lv_obj_align(b, LV_ALIGN_TOP_LEFT, 62 + i * 130, 0);
    if (bool(i) == colorsOfRings) lv_obj_set_style_bg_color(b, lv_color_hex(t.primary), 0);
  }
  const int chosen = chosenColor();
  lv_obj_t* fields = lv_obj_create(screen);
  lv_obj_remove_style_all(fields);
  lv_obj_set_size(fields, 4 * kColorW, 4 * kColorH);
  lv_obj_align(fields, LV_ALIGN_TOP_LEFT, 6, 46);
  lv_obj_add_event_cb(fields, drawColors, LV_EVENT_DRAW_MAIN, nullptr);
  lv_obj_add_event_cb(fields, tapColors, LV_EVENT_CLICKED, nullptr);
  lv_obj_t* preview = radar_view::addPreview(screen);
  lv_obj_set_size(preview, 98, 100);
  lv_obj_align(preview, LV_ALIGN_TOP_LEFT, 218, 46);
  lv_obj_t* name = lv_label_create(screen);
  lv_label_set_text(name, palette::name(chosen, t.dark));
  lv_obj_set_style_text_font(name, &lv_font_montserrat_14, 0);
  lv_obj_align(name, LV_ALIGN_TOP_MID, 107, 156);
  lv_obj_t* standard = ui::addButton(screen, text::kTheme, [](lv_event_t*) { chooseColor(0); });
  lv_obj_set_size(standard, 98, 44);
  lv_obj_align(standard, LV_ALIGN_TOP_LEFT, 218, 190);
  if (chosen == 0) lv_obj_set_style_bg_color(standard, lv_color_hex(t.primary), 0);
}

void fillSettings(lv_obj_t* list) {
  char buf[48];
  switch (settingsTab) {
    case kMapTab: {
      const auto& cfg = ::settings::radar();
      char center[40];
      coordinates::formatMinutes(center, sizeof(center), cfg.lat, cfg.lon);
      snprintf(buf, sizeof(buf), "%s\n%s", text::kCenter, cfg.centerName()[0] ? cfg.centerName() : center);
      addCenterRow(list, buf);
      char range[16];
      formatRange(range, sizeof(range), view::active().rangeNm);
      snprintf(buf, sizeof(buf), "%s: %s", text::kRange, range);
      addEntry(list, LV_SYMBOL_PLUS, buf, [](lv_event_t*) { ui::open(radar_view::rangeTable); });
      formatBand(buf, sizeof(buf), view::active());
      addEntry(list, LV_SYMBOL_UP, buf, [](lv_event_t*) { ui::open(altitude); });
      if (map_layer::available()) {
        addEntry(list, LV_SYMBOL_IMAGE, text::kLayers, [](lv_event_t*) { ui::open(layers); });
      }
      break;
    }
    case kTrafficTab:
      snprintf(buf, sizeof(buf), text::kEmergencyList, emergency_view::count().all);
      addEntry(list, LV_SYMBOL_BELL, buf, [](lv_event_t*) { emergency_view::openList(); });
      emergency_view::formatSetting(buf, sizeof(buf));
      addEntry(list, LV_SYMBOL_WARNING, buf,
               [](lv_event_t*) { ui::open(emergency_view::settings); });
      addSwitch<::settings::trafficOnly, ::settings::setTrafficOnly>(list, LV_SYMBOL_EYE_OPEN,
                                                                     text::kOnlyMarked);
      break;
    case kVisualTab:
      addSwitch<::settings::rings, ::settings::setRings>(list, LV_SYMBOL_EYE_OPEN, text::kRings);
      addEntry(list, LV_SYMBOL_GPS, ::settings::planes() ? text::kPlanes : text::kArrows,
               [](lv_event_t* e) {
                 ::settings::setPlanes(!::settings::planes());
                 lv_label_set_text(lv_obj_get_child(lv_event_get_current_target_obj(e), 1),
                                   ::settings::planes() ? text::kPlanes : text::kArrows);
               });
      addEntry(list, LV_SYMBOL_TINT, text::kColors, [](lv_event_t*) { ui::open(colors); });
      addEntry(list, LV_SYMBOL_IMAGE, text::kTheme, [](lv_event_t*) { ui::open(themes); });
      addEntry(list, LV_SYMBOL_PLUS,
               ::settings::plusZoomsIn() ? text::kPlusZoom : text::kPlusRange, [](lv_event_t* e) {
                 ::settings::setPlusZoomsIn(!::settings::plusZoomsIn());
                 lv_label_set_text(lv_obj_get_child(lv_event_get_current_target_obj(e), 1),
                                   ::settings::plusZoomsIn() ? text::kPlusZoom : text::kPlusRange);
               });
      break;
    default:
      addEntry(list, LV_SYMBOL_WIFI, text::kWifi, [](lv_event_t*) { ui::open(wifi); });
      addEntry(list, LV_SYMBOL_HOME, text::kWeb, [](lv_event_t*) { ui::open(webAccess); });
      addEntry(list, LV_SYMBOL_SD_CARD, text::kSdCard, [](lv_event_t*) { ui::open(sdCard); });
      if (updater::configured()) {
        addEntry(list, LV_SYMBOL_DOWNLOAD, text::kUpdates, [](lv_event_t*) { ui::open(update_screen::build); });
      }
      addEntry(list, LV_SYMBOL_FILE, text::kAbout, [](lv_event_t*) { ui::open(about); });
      addEntry(list, LV_SYMBOL_REFRESH, restartAsked ? text::kReallyRestart : text::kRestart,
               [](lv_event_t*) {
                 if (restartAsked) ESP.restart();
                 restartAsked = true;
                 ui::rebuild();
               });
      addEntry(list, LV_SYMBOL_TRASH, text::kReset, [](lv_event_t*) { ui::open(factoryReset); });
  }
}

}  // namespace

void readCard() {
  if (sd_writer::inUse()) return;  // an update is being loaded
  sd_card::begin();
  map_layer::begin();
  route_info::begin();
}

// The last question is asked where the finger is not: a double tap does not delete anything.
void factoryReset(lv_obj_t* screen) {
  static bool asked;
  if (!resetAgain) asked = false;
  resetAgain = false;
  ui::addHeader(screen, text::kReset);
  lv_obj_t* info = lv_label_create(screen);
  lv_obj_set_width(info, kScreenW - 20);
  lv_label_set_text(info, text::kResetText);
  lv_obj_align(info, LV_ALIGN_TOP_LEFT, 10, ui::kHeaderHeight + 10);
  lv_obj_t* cancel = ui::addButton(screen, text::kCancel, [](lv_event_t*) { ui::back(); });
  lv_obj_t* erase = ui::addButton(screen, asked ? text::kReallyReset : text::kResetButton, [](lv_event_t*) {
    if (asked) ::settings::eraseAll();
    asked = resetAgain = true;
    ui::rebuild();
  });
  for (lv_obj_t* b : {cancel, erase}) {
    lv_obj_set_size(b, 150, 44);
    lv_obj_set_style_pad_all(b, 0, 0);
  }
  lv_obj_align(cancel, asked ? LV_ALIGN_BOTTOM_LEFT : LV_ALIGN_BOTTOM_RIGHT, asked ? 6 : -6, -6);
  lv_obj_align(erase, asked ? LV_ALIGN_BOTTOM_RIGHT : LV_ALIGN_BOTTOM_LEFT, asked ? -6 : 6, -6);
  if (asked) {
    lv_obj_set_style_bg_color(erase, lv_color_hex(theme::current().alert), 0);
    lv_obj_set_style_text_color(erase, lv_color_white(), 0);
  }
}

void sdCard(lv_obj_t* screen) {
  ui::addHeader(screen, text::kSdCard);
  lv_obj_t* list = addList(screen);
  auto add = [list](const char* s) {
    lv_obj_t* label = lv_label_create(list);
    lv_obj_set_width(label, lv_pct(100));
    lv_label_set_text(label, s);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_14, 0);
  };
  char buf[64];
  switch (sd_card::state()) {
    case sd_card::State::None: add(text::kSdNone); break;
    case sd_card::State::WrongFormat: add(text::kSdFormat); break;
    case sd_card::State::Lost: add(text::kSdLost); break;
    case sd_card::State::Ready: {
      const unsigned tenths = sd_card::sizeMb() * 10 / 1024;
      snprintf(buf, sizeof(buf), text::kSdReady, tenths / 10, tenths % 10);
      add(buf);
      for (int i = 0; i < sd_card::kFiles; ++i) {
        const auto f = sd_card::File(i);
        const unsigned d = sd_card::date(f);
        if (sd_card::has(f)) {
          snprintf(buf, sizeof(buf), "%s: %04u-%02u-%02u", text::kSdFiles[i], d / 10000, d / 100 % 100, d % 100);
        } else {
          snprintf(buf, sizeof(buf), "%s: %s (%s)", text::kSdFiles[i], text::kSdMissing, sd_card::fileName(f));
        }
        add(buf);
      }
    }
  }
  addEntry(list, LV_SYMBOL_REFRESH, text::kSdAgain, [](lv_event_t*) {
    readCard();
    ui::rebuild();
  });
}

void settings(lv_obj_t* screen) {
  if (theme::current().mcdu) {
    mcdu::page(screen);
    return;
  }
  ui::addHeader(screen, "");
  const char* const names[kTabs] = {text::kTabMap, text::kTabTraffic, text::kTabVisual,
                                    text::kTabSystem};
  constexpr int kFirst = 59, kWidth = 54;
  for (int i = 0; i < kTabs; ++i) {
    lv_obj_t* b = ui::addButton(
        screen, names[i],
        [](lv_event_t* e) {
          settingsTab = int(intptr_t(lv_event_get_user_data(e)));
          restartAsked = false;
          ui::rebuild();
        },
        reinterpret_cast<void*>(intptr_t(i)));
    lv_obj_set_size(b, kWidth, ui::kHeaderHeight);
    lv_obj_align(b, LV_ALIGN_TOP_LEFT, kFirst + i * (kWidth + 2), 0);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_set_style_text_font(b, &lv_font_montserrat_12, 0);
    if (i == settingsTab) {
      lv_obj_set_style_bg_color(b, lv_color_hex(theme::current().primary), 0);
    }
  }
  lv_obj_t* help = ui::addButton(screen, "?", [](lv_event_t*) { ui::open(radar_view::help); });
  lv_obj_set_size(help, 36, ui::kHeaderHeight);
  lv_obj_align(help, LV_ALIGN_TOP_RIGHT, 0, 0);
  lv_obj_set_style_pad_all(help, 0, 0);
  fillSettings(addList(screen));
}

void openColors(bool rings) {
  colorsOfRings = rings;
  ui::open(colors);
}

void themes(lv_obj_t* screen) {
  ui::addHeader(screen, text::kTheme);
  lv_obj_t* list = addList(screen);
  for (int i = 0; i < theme::count(); ++i) {
    const bool active = i == theme::currentIndex();
    addEntry(
        list, active ? LV_SYMBOL_OK : "", theme::get(i).name,
        [](lv_event_t* e) {
          theme::select(int(intptr_t(lv_event_get_user_data(e))));
          settings::setThemeIndex(theme::currentIndex());
          ui::rebuild();
        },
        reinterpret_cast<void*>(intptr_t(i)));
  }
}

namespace {

bool chooseUpper = false;

bool readLevel(const char* s, double& value) {
  int fl;
  if (mcdu_entry::level(s, chooseUpper, fl) != mcdu_entry::Result::Ok) return false;
  value = fl;
  return true;
}
void useLevel(double value) {
  auto c = view::active();
  band::choose(c.minFl, c.maxFl, chooseUpper, int(value));
  view::change(c);
}

void altitudeTable(lv_obj_t* screen) {
  const auto& cfg = view::active();
  const int now = chooseUpper ? cfg.maxFl : cfg.minFl;
  char title[40], level[16];
  formatFl(level, sizeof(level), now);
  snprintf(title, sizeof(title), "%s: %s", chooseUpper ? text::kUpper : text::kLower, level);
  ui::addHeader(screen, title);
  addNumberKey(screen, text::kLevelHint, readLevel, useLevel, true, 3);
  for (int i = 0; i < band::choices(chooseUpper); ++i) {
    const int level = band::choice(chooseUpper, i);
    char buf[16];
    formatFl(buf, sizeof(buf), level);
    lv_obj_t* b = ui::addButton(screen, buf, [](lv_event_t* e) {
      auto c = view::active();
      band::choose(c.minFl, c.maxFl, chooseUpper, int(intptr_t(lv_event_get_user_data(e))));
      view::change(c);
      ui::back();
    }, reinterpret_cast<void*>(intptr_t(level)));
    lv_obj_set_size(b, 101, 44);
    lv_obj_align(b, LV_ALIGN_TOP_LEFT, 4 + i % 3 * 105, 47 + i / 3 * 48);
    if (level == now) lv_obj_set_style_bg_color(b, lv_color_hex(theme::current().primary), 0);
  }
}

}  // namespace

void about(lv_obj_t* screen) {
  ui::addHeader(screen, text::kAbout);
  lv_obj_t* list = addList(screen);
  auto add = [list](const char* s, bool muted) {
    lv_obj_t* label = lv_label_create(list);
    lv_obj_set_width(label, lv_pct(100));
    lv_label_set_text(label, s);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_14, 0);
    if (muted) lv_obj_set_style_text_color(label, lv_color_hex(theme::current().textMuted), 0);
  };
  char version[32];
  snprintf(version, sizeof(version), "%s %s", kProduct, kVersion);
  add(version, false);
  for (const auto& c : text::kCredits) {
    add(c.what, true);
    add(c.who, false);
  }
}

void openAltitudeTable(bool upper) {
  chooseUpper = upper;
  ui::open(altitudeTable);
}

// Two rows, upper limit above the lower one: step down, value (opens the table), step up,
// type a value.
void altitude(lv_obj_t* screen) {
  ui::addHeader(screen, text::kAltitude);
  for (int row = 0; row < 2; ++row) {  // 0: lower limit, 1: upper limit
    const int y = 62 + (1 - row) * 70;
    lv_obj_t* name = lv_label_create(screen);
    lv_label_set_text(name, row == 0 ? text::kLower : text::kUpper);
    lv_obj_align(name, LV_ALIGN_TOP_LEFT, 8, y + 16);
    const auto& cfg = view::active();
    char buf[16];
    formatFl(buf, sizeof(buf), row == 0 ? cfg.minFl : cfg.maxFl);
    // The value itself opens a table with all levels.
    lv_obj_t* value = ui::addButton(screen, buf, [](lv_event_t* e) {
      openAltitudeTable(lv_event_get_user_data(e) != nullptr);
    }, reinterpret_cast<void*>(intptr_t(row)));
    lv_obj_set_size(value, 88, 52);
    lv_obj_align(value, LV_ALIGN_TOP_LEFT, 122, y);
    lv_obj_t* type = ui::addButton(screen, LV_SYMBOL_KEYBOARD, [](lv_event_t* e) {
      chooseUpper = lv_event_get_user_data(e) != nullptr;
      numberKey = {text::kLevelHint, readLevel, useLevel, true, 3};
      askNumber(false);
    }, reinterpret_cast<void*>(intptr_t(row)));
    lv_obj_set_size(type, 48, 52);
    lv_obj_align(type, LV_ALIGN_TOP_LEFT, 268, y);
    for (int up = 0; up < 2; ++up) {
      lv_obj_t* b = lv_button_create(screen);
      lv_obj_set_size(b, 50, 52);
      lv_obj_align(b, LV_ALIGN_TOP_LEFT, up ? 214 : 68, y);
      lv_obj_t* label = lv_label_create(b);
      lv_label_set_text(label, up ? LV_SYMBOL_PLUS : LV_SYMBOL_MINUS);
      lv_obj_center(label);
      lv_obj_add_event_cb(
          b,
          [](lv_event_t* e) {
            const int code = int(intptr_t(lv_event_get_user_data(e)));
            auto c = view::active();
            band::step(c.minFl, c.maxFl, code & 2, code & 1);
            view::change(c);
            ui::rebuild();
          },
          LV_EVENT_CLICKED, reinterpret_cast<void*>(intptr_t(row * 2 + up)));
    }
  }
  const auto& cfg = view::active();
  lv_obj_t* hint = lv_label_create(screen);
  lv_label_set_text(hint, cfg.maxFl == band::kGround   ? text::kOnlyGroundHint
                          : cfg.minFl == band::kGround ? text::kWithGroundHint
                                                       : text::kOnlyFlyingHint);
  lv_obj_set_style_text_color(hint, lv_color_hex(theme::current().textMuted), 0);
  lv_obj_align(hint, LV_ALIGN_BOTTOM_LEFT, 12, -12);
}

void webAccess(lv_obj_t* screen) {
  ui::addHeader(screen, text::kWeb);
  auto askPassword = [](lv_event_t*) {
    ui::TextRequest r;
    r.title = text::kWebNewPassword;
    r.minLength = WebInterface::kMinPassword;
    r.maxLength = 63;
    r.password = true;
    r.onDone = [](const String& password) {
      web->setPassword(password);
      ui::rebuild();
    };
    ui::askText(std::move(r));
  };

  lv_obj_t* info = lv_label_create(screen);
  lv_obj_align(info, LV_ALIGN_TOP_LEFT, 10, ui::kHeaderHeight + 8);
  lv_obj_t* set = ui::addButton(screen, web->hasPassword() ? text::kWebNewPassword
                                                           : text::kWebSetPassword,
                                askPassword);
  lv_obj_set_size(set, 150, 44);
  lv_obj_align(set, LV_ALIGN_BOTTOM_LEFT, 6, -6);
  if (!web->hasPassword()) {
    lv_obj_set_width(info, kScreenW - 20);
    lv_label_set_text(info, text::kWebIntro);
    return;
  }

  lv_obj_t* toggle = ui::addButton(
      screen, web->enabled() ? text::kSwitchOff : text::kSwitchOn, [](lv_event_t*) {
        web->setEnabled(!web->enabled());
        ui::rebuild();
      });
  lv_obj_set_size(toggle, 150, 44);
  lv_obj_align(toggle, LV_ALIGN_BOTTOM_RIGHT, -6, -6);
  lv_obj_set_width(info, 170);
  if (!web->enabled()) {
    lv_label_set_text(info, text::kWebOff);
  } else if (net->state() != WifiManager::State::Connected) {
    lv_label_set_text(info, text::kNoWifi);
  } else {
    char url[40];
    snprintf(url, sizeof(url), "http://%s/", net->ip().c_str());
    lv_label_set_text(info, url);
    lv_obj_t* qr = lv_qrcode_create(screen);
    lv_qrcode_set_size(qr, 116);
    lv_qrcode_set_dark_color(qr, lv_color_black());
    lv_qrcode_set_light_color(qr, lv_color_white());
    lv_qrcode_update(qr, url, strlen(url));
    // Scanners need a white margin.
    lv_obj_set_style_border_color(qr, lv_color_white(), 0);
    lv_obj_set_style_border_width(qr, 8, 0);
    lv_obj_align(qr, LV_ALIGN_TOP_RIGHT, -8, ui::kHeaderHeight + 6);
  }
}

}  // namespace screens
