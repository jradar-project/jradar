// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
#include "ui/radar_view.hpp"

#include <time.h>

#include <algorithm>

#include "favorites.hpp"
#include "memory_watch.hpp"
#include "radar/geo.hpp"
#include "power_watch.hpp"
#include "radar/map_layer.hpp"
#include "radar/mcdu_entry.hpp"
#include "radar/route_info.hpp"
#include "radar/parser.hpp"
#include "radar/view.hpp"
#include "settings.hpp"
#include "ui/emergency_view.hpp"
#include "ui/screens.hpp"
#include "ui/symbols.hpp"
#include "ui/text.hpp"
#include "ui/theme.hpp"
#include "ui/ui.hpp"
#include "ui/update_screen.hpp"
#include "update/updater.hpp"

namespace radar_view {
namespace {

// The map is on the left, a bar with buttons on the right.
constexpr int kMapW = 272, kBarW = kScreenW - kMapW;
constexpr int kCenterX = kMapW / 2, kCenterY = kScreenH / 2;
constexpr int kRadius = 114;       // pixels of the outer ring
constexpr int kTouchRadius = 28;   // pixels around an aircraft
constexpr int kLabelMargin = 8;    // pixels around its label
constexpr uint32_t kStaleMs = 45000;
constexpr uint32_t kErrorMs = 15000;  // a single failed request is not worth a message
constexpr float kGroundLabelRange = 10;  // NM, above it ground traffic is only dots

const lv_font_t* const kLabelFont = &lv_font_montserrat_12;
constexpr int kLineHeight = 13;

// Everything needed for drawing. Fixed arrays: this runs every second, and a
// failed allocation would restart the device.
struct Plot {
  int16_t x, y;
  int16_t labelX, labelY;
  uint8_t labelW, labelH;
  int8_t label;  // index in labels, -1: none
  uint8_t shape : 4;
  uint8_t onGround : 1, hasTrack : 1, emergency : 1, active : 1;
  bool favorite;
  int16_t track;
  uint16_t index;  // in the data, only valid while the plots are built
  float distance;  // for sorting
  uint32_t id;     // see idOf()
};
struct Label {
  char name[10];
  char level[12];
  const char* squawk;  // of an emergency, red behind the name, otherwise ""
  uint8_t squawkX;
};
constexpr int kMaxLabels = 48;
Plot plots[kMaxAircraft];
Label labels[kMaxLabels];
int plotCount = 0, labelCount = 0;
int inView = 0;  // also those that the filter hides

// The address as a number: 6 hexadecimal digits, "~" marks other systems.
uint32_t idOf(const char* hex) {
  const bool other = hex[0] == '~';
  return hex[0] ? uint32_t(strtoul(hex + other, nullptr, 16)) | (other ? 0x1000000 : 0) : UINT32_MAX;
}

const char* nameOf(const Aircraft& a) {
  return a.callsign[0] ? a.callsign : a.registration[0] ? a.registration : a.hex;
}

const char* kindOf(const Aircraft& a) {
  switch (a.shape()) {
    case Shape::Vehicle: return text::kVehicle;
    case Shape::RescueVehicle: return text::kRescueVehicle;
    case Shape::Tower: return text::kTower;
    default: return a.type;
  }
}

// Altitude in hundreds of feet with + for climbing and - for sinking, and the
// ground speed in knots if known: "350+/452K". On the ground only the speed while
// moving, "15K": without an altitude it is clear that the aircraft is not flying.
void formatLevel(char (&out)[12], const Aircraft& a) {
  out[0] = 0;
  if (a.onGround) {
    if (a.speedKt > 0) snprintf(out, sizeof(out), "%dK", std::min<int>(a.speedKt, 999));
    return;
  }
  if (!a.hasAltitude) return;
  const char* trend = a.verticalRate > 250 ? "+" : a.verticalRate < -250 ? "-" : "";
  const int n = snprintf(out, sizeof(out), "%03d%s", int(constrain(a.altitudeFt / 100, 0L, 999L)), trend);
  if (a.speedKt > 0) {
    snprintf(out + n, sizeof(out) - n, "/%03dK", std::min<int>(a.speedKt, 999));
  }
}

AdsbClient* client = nullptr;
WifiManager* net = nullptr;

AdsbClient::Status status;
bool dataFull = false;  // the farthest aircraft are missing
char selected[8] = "";
Aircraft selectedData;  // last data of the selected aircraft

lv_obj_t* canvas = nullptr;
lv_obj_t* statusLabel = nullptr;
lv_obj_t* followLabel = nullptr;  // values of the followed aircraft, below the status
lv_obj_t* sourceLabel = nullptr;  // where the data come from, at the bottom left
lv_obj_t* clockLabel = nullptr;   // Zulu, at the bottom right of the map
constexpr int kFollowH = 70;       // with the status
lv_obj_t* panel = nullptr;
lv_obj_t* panelLabel = nullptr;
lv_obj_t* followButton = nullptr;
lv_obj_t* emergencyButton = nullptr;
lv_obj_t* powerButton = nullptr;   // the visible ones of these three are below each other
lv_obj_t* updateButton = nullptr;
lv_obj_t* starButton = nullptr;
lv_obj_t* homeButton = nullptr;

int textWidth(const char* s) {
  lv_point_t size;
  lv_text_get_size(&size, s, kLabelFont, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  return size.x;
}

// At larger ranges ground traffic is only dots, unless nothing else is shown.
bool showsGroundFully() {
  const auto& cfg = view::active();
  return cfg.rangeNm <= kGroundLabelRange || cfg.maxFl == band::kGround;
}

// ---- Layout -------------------------------------------------------------

struct Box {
  int16_t x0, y0, x1, y1;
  bool overlaps(const Box& o) const {
    return x0 < o.x1 && o.x0 < x1 && y0 < o.y1 && o.y0 < y1;
  }
};
Box taken[kMaxAircraft + kMaxLabels + 8 + 2 * map_layer::kMaxCities];
int takenCount = 0;

bool scaleOpen();
void closeScale();

Box box(int x0, int y0, int x1, int y1) {
  return {int16_t(x0), int16_t(y0), int16_t(x1), int16_t(y1)};
}
void take(const Box& b) {
  if (takenCount < int(sizeof(taken) / sizeof(taken[0]))) taken[takenCount++] = b;
}
// The areas from "from" to "to" (without it) do not count.
bool isFree(const Box& b, int from = 0, int to = 0) {
  for (int i = 0; i < takenCount; ++i) {
    if ((i < from || i >= to) && taken[i].overlaps(b)) return false;
  }
  return true;
}

// ---- Names of cities ----
// Aircraft come first: their labels are placed as if there were no cities. A name takes
// what is free around its point, if necessary farther away with a line to it. It stays
// there until something covers it, and returns after its better place was free for a while.
struct CityName {
  char text[sizeof(map_layer::City::text)] = "";  // to recognize it when the map changes
  int8_t spot = -1;                               // -1: no room
  int8_t better = -1;                             // free spot that is preferred
  uint32_t betterSince = 0;
  Box box;
};
CityName cityNames[map_layer::kMaxCities];
constexpr uint32_t kReturnMs = 4000;
constexpr int kNearSpots = 4, kSpots = kNearSpots + 32;

Box citySpot(const map_layer::City& c, int spot, int w) {
  constexpr int h = kLineHeight, d = 5;
  switch (spot) {
    case 0: return box(c.x + d, c.y - h / 2, c.x + d + w, c.y - h / 2 + h);
    case 1: return box(c.x - d - w, c.y - h / 2, c.x - d, c.y - h / 2 + h);
    case 2: return box(c.x - w / 2, c.y - d - h, c.x - w / 2 + w, c.y - d);
    case 3: return box(c.x - w / 2, c.y + d, c.x - w / 2 + w, c.y + d + h);
  }
  // Farther away: rings of eight directions.
  static constexpr int8_t kDirections[8][2] = {{1, -1}, {1, 1}, {-1, -1}, {-1, 1}, {0, -1}, {0, 1}, {1, 0}, {-1, 0}};
  const int8_t* to = kDirections[(spot - kNearSpots) % 8];
  const int away = 14 + (spot - kNearSpots) / 8 * 15;
  const int x = to[0] > 0 ? c.x + away : to[0] < 0 ? c.x - away - w : c.x - w / 2;
  const int y = to[1] > 0 ? c.y + away : to[1] < 0 ? c.y - away - h : c.y - h / 2;
  return box(x, y, x + w, y + h);
}

void placeCities() {
  int count;
  const auto* cities = map_layer::cities(count);
  const uint32_t now = millis();
  CityName before[map_layer::kMaxCities];
  std::copy(cityNames, cityNames + map_layer::kMaxCities, before);
  for (int i = 0; i < count; ++i) take(box(cities[i].x - 2, cities[i].y - 2, cities[i].x + 3, cities[i].y + 3));
  for (int i = 0; i < count; ++i) {
    CityName& n = cityNames[i];
    const auto* old = std::find_if(before, before + map_layer::kMaxCities,
                                   [&](const CityName& b) { return !strcmp(b.text, cities[i].text); });
    n = old < before + map_layer::kMaxCities ? *old : CityName{};
    strcpy(n.text, cities[i].text);
    const int w = textWidth(n.text) + 2;
    auto free = [&](int spot) {
      const Box b = citySpot(cities[i], spot, w);
      return b.x0 >= 0 && b.y0 >= 0 && b.x1 <= kMapW && b.y1 <= kScreenH && isFree(b);
    };
    int best = 0;
    while (best < kSpots && !free(best)) ++best;
    if (best == kSpots) {
      n.spot = -1;
      continue;
    }
    if (n.spot < 0 || !free(n.spot)) {
      n.spot = int8_t(best);
      n.better = -1;
    } else if (best >= n.spot) {
      n.better = -1;
    } else if (n.better != best) {
      n.better = int8_t(best);
      n.betterSince = now;
    } else if (now - n.betterSince >= kReturnMs) {
      n.spot = int8_t(best);
      n.better = -1;
    }
    n.box = citySpot(cities[i], n.spot, w);
    take(n.box);
  }
}

constexpr float kFarRange = 75;  // NM, from here on the symbols are smaller
bool farSymbols() { return view::active().rangeNm >= kFarRange; }

symbols::Picture pictureOf(Shape shape, bool important) {
  return symbols::choose(shape, settings::planes(), farSymbols() && !important);
}

// Pixels from the middle of the symbol to its edge.
int halfOf(const Plot& p) {
  if (p.onGround && !showsGroundFully()) return 1;
  if (!isAircraft(Shape(p.shape))) return 3;
  return symbols::half(pictureOf(Shape(p.shape), p.active));
}

void placeLabels(const AircraftList& aircraft) {
  const bool followed = view::followed() != nullptr;
  labelCount = takenCount = 0;
  // Areas covered by buttons and status texts.
  for (lv_obj_t* b : {emergencyButton, powerButton, updateButton}) {
    if (lv_obj_is_hidden(b)) continue;
    const int y = lv_obj_get_y_aligned(b);
    take(box(0, y, lv_obj_get_style_width(b, LV_PART_MAIN) + 2, y + lv_obj_get_style_height(b, LV_PART_MAIN) + 2));
  }
  if (scaleOpen()) take(box(kScreenW - 98, 0, kMapW, kScreenH));
  else if (view::moved()) take(box(kMapW - 48, 0, kMapW, 40));
  take(followed ? box(0, 0, 140, kFollowH) : box(0, 0, 110, map_layer::centeredAirport()[0] ? 32 : 18));
  take(box(0, kScreenH - 18, map_layer::showsLayout() ? 190 : 60, kScreenH));
  take(box(kMapW - 50, kScreenH - 19, kMapW, kScreenH));  // clock
  const int firstSymbol = takenCount;
  for (int i = 0; i < plotCount; ++i) {
    const int r = std::max(2, halfOf(plots[i]) * 2 / 3);
    take(box(plots[i].x - r, plots[i].y - r, plots[i].x + r, plots[i].y + r));
  }
  const int endOfSymbols = takenCount;
  const bool groundLabels = showsGroundFully();
  for (int i = 0; i < plotCount && labelCount < kMaxLabels; ++i) {
    ui::serviceTouch();
    Plot& p = plots[i];
    // The first one is the selected or followed aircraft: always labeled.
    const bool important = i == 0 && (selected[0] || followed);
    if (!important && p.onGround && !groundLabels) continue;
    if (!important && Shape(p.shape) == Shape::Tower) continue;
    Label& label = labels[labelCount];
    const Aircraft a = aircraft.get(p.index);
    snprintf(label.name, sizeof(label.name), "%s", nameOf(a));
    formatLevel(label.level, a);
    label.squawk = p.emergency ? squawkOf(a.emergency()) : "";
    label.squawkX = uint8_t(textWidth(label.name) + 5);
    const int nameWidth = label.squawk[0] ? label.squawkX + textWidth(label.squawk) : textWidth(label.name);
    const int w = std::max(nameWidth, textWidth(label.level)) + 2;
    const int h = label.level[0] ? 2 * kLineHeight : kLineHeight;
    const int d = std::max(6, halfOf(p) + 1);
    const Box options[] = {box(p.x + d, p.y - h / 2, p.x + d + w, p.y + h / 2),
                           box(p.x - d - w, p.y - h / 2, p.x - d, p.y + h / 2),
                           box(p.x - w / 2, p.y + d, p.x + w / 2, p.y + d + h),
                           box(p.x - w / 2, p.y - d - h, p.x + w / 2, p.y - d)};
    const Box* place = nullptr;
    // An emergency may cover other aircraft if there is no free place, but no buttons and labels.
    for (int attempt = 0; !place && attempt <= int(p.emergency); ++attempt) {
      for (const Box& b : options) {
        if (b.x0 < 0 || b.y0 < 0 || b.x1 > kMapW || b.y1 > kScreenH) continue;
        if (!important && !(attempt ? isFree(b, firstSymbol, endOfSymbols) : isFree(b))) continue;
        place = &b;
        break;
      }
    }
    if (place) {
      const Box& b = *place;
      p.labelX = b.x0;
      p.labelY = b.y0;
      p.labelW = uint8_t(std::min(w, 255));
      p.labelH = uint8_t(h);
      p.label = int8_t(labelCount++);
      take(b);
    }
  }
  // The details cover the lower part of the map.
  if (selected[0]) take(box(0, kScreenH - 100, kMapW, kScreenH));
  placeCities();
}

geo::Offset currentOffset(const Aircraft& a) {
  const auto& cfg = view::active();
  float lat, lon;
  view::positionNow(a, status.receivedMs, lat, lon);
  return geo::offset(cfg.lat, cfg.lon, lat, lon);
}

void shownBand(int& low, int& high);  // also while a finger moves the scale
void updatePlots(const AircraftList& aircraft) {
  plotCount = inView = 0;
  const auto& cfg = view::active();
  const float scale = kRadius / cfg.rangeNm;
  int low, high;
  shownBand(low, high);
  const auto* followed = view::followed();
  for (size_t i = 0; i < aircraft.size() && plotCount < int(kMaxAircraft); ++i) {
    ui::serviceTouch();
    const Aircraft a = aircraft.get(i);
    const bool isFollowed = followed && !strcmp(a.hex, followed->aircraft.hex);
    if (followed && followed->only && !isFollowed) continue;
    const auto* favorite = favorites::match(a.callsign, a.registration);
    const bool marked = favorite && favorite->marked;
    const bool isActive = isFollowed || !strcmp(a.hex, selected);
    const geo::Offset o = currentOffset(a);
    const float x = kCenterX + o.east * scale, y = kCenterY - o.north * scale;
    if (x < 0 || x >= kMapW || y < 0 || y >= kScreenH) continue;
    ++inView;
    // The scale shows its effect at once, before new data arrives.
    if (!isActive && !band::shows(low, high, a.onGround, a.hasAltitude, a.altitudeFt)) continue;
    if (settings::trafficOnly() && !marked && !isActive) continue;
    Plot& p = plots[plotCount++];
    p.x = int16_t(lroundf(x));
    p.y = int16_t(lroundf(y));
    p.label = -1;
    p.shape = uint8_t(a.shape());
    p.onGround = a.onGround;
    p.hasTrack = a.hasTrack;
    p.emergency = a.emergency() != Emergency::None && !a.onGround;
    p.active = isActive;
    p.favorite = marked;
    p.track = a.track;
    p.index = uint16_t(i);
    p.distance = a.distanceNm;
    p.id = idOf(a.hex);
  }
  // The selected aircraft first, then emergencies, favorites and the nearest: in this order
  // they get their labels.
  const uint32_t first = idOf(selected[0] ? selected : followed ? followed->aircraft.hex : "");
  std::sort(plots, plots + plotCount, [first](const Plot& l, const Plot& r) {
    const bool ls = l.id == first, rs = r.id == first;
    if (ls != rs) return ls;
    if (l.emergency != r.emergency) return l.emergency > r.emergency;
    if (l.favorite != r.favorite) return l.favorite;
    return l.distance < r.distance;
  });
  placeLabels(aircraft);
}

// Names of taxiways only where no aircraft and no label is.
bool nameFree[32];
void placeNames() {
  int count;
  const auto* names = map_layer::names(count);
  for (int i = 0; i < count && i < int(sizeof(nameFree)); ++i) {
    const Box b = box(names[i].x - 5, names[i].y - 7, names[i].x + 9, names[i].y + 7);
    nameFree[i] = b.x0 >= 0 && b.y0 >= 0 && b.x1 <= kMapW && b.y1 <= kScreenH && isFree(b);
    if (nameFree[i]) take(b);
  }
}

// ---- Drawing ------------------------------------------------------------

void drawText(lv_layer_t* layer, int x, int y, const char* s, uint32_t color, int width = 100) {
  lv_draw_label_dsc_t d;
  lv_draw_label_dsc_init(&d);
  d.font = kLabelFont;
  d.color = lv_color_hex(color);
  d.text = s;
  d.text_local = 1;
  const lv_area_t area = {x, y, x + width, y + kLineHeight + 2};
  lv_draw_label(layer, &d, &area);
}

void drawLine(lv_layer_t* layer, int x0, int y0, int x1, int y1, uint32_t color) {
  lv_draw_line_dsc_t d;
  lv_draw_line_dsc_init(&d);
  d.color = lv_color_hex(color);
  d.width = 1;
  d.p1 = {x0, y0};
  d.p2 = {x1, y1};
  lv_draw_line(layer, &d);
}

void drawCircle(lv_layer_t* layer, int x, int y, int r, uint32_t color, bool filled) {
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.radius = LV_RADIUS_CIRCLE;
  d.bg_opa = filled ? LV_OPA_COVER : LV_OPA_TRANSP;
  d.bg_color = lv_color_hex(color);
  d.border_width = filled ? 0 : 1;
  d.border_color = lv_color_hex(color);
  const lv_area_t area = {x - r, y - r, x + r, y + r};
  lv_draw_rect(layer, &d, &area);
}

void drawTriangle(lv_layer_t* layer, const lv_point_precise_t (&p)[3], uint32_t color) {
  lv_draw_triangle_dsc_t d;
  lv_draw_triangle_dsc_init(&d);
  d.color = lv_color_hex(color);
  std::copy(p, p + 3, d.p);
  lv_draw_triangle(layer, &d);
}

// Writes into the picture directly. LVGL would need memory for each symbol, and
// there can be hundreds.
class Pixels {
 public:
  Pixels(lv_layer_t* layer, uint32_t color) : layer_(layer) {
    map_layer::finishDrawing(layer);  // what is below has to be there first
    const uint16_t c = lv_color_to_u16(lv_color_hex(color));
    r_ = c >> 11;
    g_ = c >> 5 & 63;
    b_ = c & 31;
  }
  void set(int x, int y, int cover) const {  // 0 to 15
    const lv_area_t& clip = layer_->_clip_area;
    if (!cover || x < clip.x1 || x > clip.x2 || y < clip.y1 || y > clip.y2) return;
    auto* at = reinterpret_cast<uint16_t*>(layer_->draw_buf->data +
                                           (y - layer_->buf_area.y1) * layer_->draw_buf->header.stride) +
               (x - layer_->buf_area.x1);
    const uint16_t old = __builtin_bswap16(*at);
    const int r = old >> 11, g = old >> 5 & 63, b = old & 31;
    *at = __builtin_bswap16(uint16_t((r + (r_ - r) * cover / 15) << 11 |
                                     (g + (g_ - g) * cover / 15) << 5 | (b + (b_ - b) * cover / 15)));
  }
  void square(int x, int y, int half) const {
    for (int v = -half; v <= half; ++v) {
      for (int u = -half; u <= half; ++u) set(x + u, y + v, 15);
    }
  }
  void disc(int x, int y, float radius) const {
    const int h = int(radius) + 1;
    for (int v = -h; v <= h; ++v) {
      for (int u = -h; u <= h; ++u) {
        set(x + u, y + v, constrain(int((radius + 0.5f - hypotf(u, v)) * 15), 0, 15));
      }
    }
  }
  void picture(int x, int y, symbols::Picture p, int step) const {
    const int h = symbols::half(p);
    if (y + h < layer_->_clip_area.y1 || y - h > layer_->_clip_area.y2) return;
    for (int v = -h; v <= h; ++v) {
      for (int u = -h; u <= h; ++u) set(x + u, y + v, symbols::cover(p, step, u, v));
    }
  }

 private:
  lv_layer_t* layer_;
  int r_, g_, b_;
};

// "important": in full size at any range.
void drawSymbol(lv_layer_t* layer, int x, int y, Shape shape, bool hasTrack, float track,
                uint32_t color, bool important = true) {
  if (shape == Shape::RescueVehicle) color = theme::current().rescue;
  const Pixels pixels(layer, color);
  const bool small = farSymbols() && !important;
  if (shape == Shape::Tower) {  // fixed transmitter
    for (int k = -2; k <= 2; ++k) {
      pixels.set(x + k, y, 15);
      if (k) pixels.set(x, y + k, 15);
    }
  } else if (!isAircraft(shape)) {
    pixels.square(x, y, 2);
  } else if (shape == Shape::Balloon) {
    pixels.disc(x, y, small ? 2.5f : 4);
  } else if (!hasTrack && shape != Shape::Helicopter) {
    pixels.disc(x, y, small ? 1.5f : 3);
  } else {
    pixels.picture(x, y, pictureOf(shape, important), symbols::stepOf(hasTrack ? track : 0));
  }
}

void drawAircraft(lv_layer_t* layer, const Plot& p) {
  const Theme& t = theme::current();
  const uint32_t color = p.emergency  ? t.alert
                         : p.active   ? t.primary
                         : p.favorite ? t.favorite
                         : p.onGround ? t.textMuted
                                      : theme::aircraftColor();
  if (p.onGround && !showsGroundFully()) {
    Pixels(layer, color).square(p.x, p.y, 1);
  } else {
    drawSymbol(layer, p.x, p.y, Shape(p.shape), p.hasTrack, p.track, color, p.active);
  }
}

void drawLabel(lv_layer_t* layer, const Plot& p) {
  const Theme& t = theme::current();
  if (p.active) drawCircle(layer, p.x, p.y, 14, t.primary, false);
  if (p.label < 0) return;
  const Label& label = labels[p.label];
  drawText(layer, p.labelX, p.labelY, label.name,
           p.active ? t.primary : p.favorite ? t.favorite : t.text);
  if (label.squawk[0]) drawText(layer, p.labelX + label.squawkX, p.labelY, label.squawk, t.alert);
  drawText(layer, p.labelX, p.labelY + kLineHeight, label.level, t.textMuted);
  map_layer::finishDrawing(layer);  // LVGL keeps 0.5 KB for each label until then
}

// The fonts have no star: filled if the aircraft is a favorite.
void drawStar(lv_event_t* e) {
  lv_obj_t* button = lv_event_get_target_obj(e);
  lv_layer_t* layer = lv_event_get_layer(e);
  lv_area_t area;
  lv_obj_get_coords(button, &area);
  const float cx = (area.x1 + area.x2) / 2.0f, cy = (area.y1 + area.y2) / 2.0f + 1;
  const bool filled = lv_obj_has_state(button, LV_STATE_CHECKED);
  const uint32_t color = theme::current().favorite;
  auto point = [&](int i) {
    const float radius = i % 2 ? 5 : 12, angle = i * 36 * geo::kDegToRad;
    return lv_point_precise_t{lv_value_precise_t(lroundf(cx + radius * sinf(angle))),
                              lv_value_precise_t(lroundf(cy - radius * cosf(angle)))};
  };
  const lv_point_precise_t middle = {lv_value_precise_t(lroundf(cx)), lv_value_precise_t(lroundf(cy))};
  for (int i = 0; i < 10; ++i) {
    const auto a = point(i), b = point(i + 1);
    if (filled) {
      drawTriangle(layer, {middle, a, b}, color);
    }
    drawLine(layer, a.x, a.y, b.x, b.y, color);
  }
}

void onDraw(lv_event_t* e) {
  lv_layer_t* layer = lv_event_get_layer(e);
  memory_watch::mark(memory_watch::Ui, "map");
  map_layer::draw(layer);
  const Theme& t = theme::current();
  const uint32_t grid = theme::ringColor();
  if (settings::rings()) {
    drawCircle(layer, kCenterX, kCenterY, kRadius, grid, false);
    drawCircle(layer, kCenterX, kCenterY, kRadius / 2, grid, false);
  }
  drawLine(layer, kCenterX, kCenterY - kRadius - 4, kCenterX, kCenterY - kRadius + 6, grid);
  drawLine(layer, kCenterX - 4, kCenterY, kCenterX + 4, kCenterY, grid);
  drawLine(layer, kCenterX, kCenterY - 4, kCenterX, kCenterY + 4, grid);
  // Nearest last, so that they are on top.
#if CYD_DEBUG
  if (symbolTest) {  // every symbol in 8 directions
    for (int kind = 0; kind <= int(Shape::Tower); ++kind) {
      for (int turn = 0; turn < 8; ++turn) {
        const int x = 24 + turn * 30, y = 12 + kind * 18;
        drawSymbol(layer, x, y, Shape(kind), true, turn * 45 + 11.25f, theme::aircraftColor(), false);
      }
    }
    return;
  }
#endif
  int nameCount, cityCount;
  const auto* cities = map_layer::cities(cityCount);
  for (int i = 0; i < cityCount; ++i) {
    const auto& c = cities[i];
    const CityName& n = cityNames[i];
    if (n.spot >= kNearSpots) {
      drawLine(layer, c.x, c.y, constrain(c.x, n.box.x0, n.box.x1), constrain(c.y, n.box.y0 + 1, n.box.y1 - 1), t.border);
    }
    if (c.chosen) drawCircle(layer, c.x, c.y, 4, t.city, false);
    Pixels(layer, t.city).square(c.x, c.y, 1);
    if (n.spot < 0 || n.box.y1 < layer->_clip_area.y1 || n.box.y0 > layer->_clip_area.y2) continue;
    drawText(layer, n.box.x0, n.box.y0, c.text, t.city, n.box.x1 - n.box.x0 + 4);
    map_layer::finishDrawing(layer);
  }
  const auto* names = map_layer::names(nameCount);
  for (int i = 0; i < nameCount; ++i) {
    if (nameFree[i]) drawText(layer, names[i].x - 5, names[i].y - 7, names[i].text, t.taxiName);
  }
  memory_watch::mark(memory_watch::Ui, "symbols");
  // The screen is drawn in strips: skip what is not in this one.
  const lv_area_t& clip = layer->_clip_area;
  for (const Plot* p = plots + plotCount - 1; p >= plots; --p) {
    if (p->y + 15 >= clip.y1 && p->y - 15 <= clip.y2) drawAircraft(layer, *p);
  }
  memory_watch::mark(memory_watch::Ui, "labels");
  for (const Plot* p = plots; p < plots + plotCount; ++p) {
    const bool visible = p->label >= 0 && p->labelY + 2 * kLineHeight + 2 >= clip.y1 && p->labelY <= clip.y2;
    if (visible || p->active) drawLabel(layer, *p);
  }
  memory_watch::mark(memory_watch::Ui, "lvgl");
}

// ---- Texts --------------------------------------------------------------

void updateClock() {
  const time_t now = time(nullptr);
  char s[8] = "";  // empty until the time has arrived
  if (now > 1700000000) {
    tm utc;
    gmtime_r(&now, &utc);
    snprintf(s, sizeof(s), "%02d%02dZ", utc.tm_hour, utc.tm_min);
  }
  if (strcmp(lv_label_get_text(clockLabel), s)) lv_label_set_text(clockLabel, s);
}

void updateStatus() {
  updateClock();
  const char* source = map_layer::showsLayout() ? text::kSourceMap : text::kSource;
  if (strcmp(lv_label_get_text(sourceLabel), source)) lv_label_set_text(sourceLabel, source);
  const Theme& t = theme::current();
  const bool online = net->state() == WifiManager::State::Connected;
  const bool stale = !status.hasData || millis() - status.receivedMs > kStaleMs;
  char buf[48];
  bool problem = true;
  if (!online) {
    snprintf(buf, sizeof(buf), "%s", text::kNoWifi);
  } else if (status.fetches > 0 && !status.ok && status.httpCode != 200 &&
             (!status.hasData || millis() - status.receivedMs > kErrorMs)) {
    snprintf(buf, sizeof(buf), text::kServiceError, status.httpCode);
  } else if (const auto* f = view::followed()) {
    problem = view::lost();
    snprintf(buf, sizeof(buf), problem ? text::kLost : text::kFollowing, nameOf(f->aircraft));
  } else if (stale) {
    snprintf(buf, sizeof(buf), "%s", text::kLoading);
  } else {
    // At the limit the farthest aircraft are missing.
    if (settings::trafficOnly()) {
      snprintf(buf, sizeof(buf), text::kFiltered, plotCount, inView);
    } else {
      snprintf(buf, sizeof(buf), text::kAircraftCount, plotCount, dataFull ? "+" : "");
    }
    problem = false;
  }
  // The code of the airport in the middle.
  const char* code = problem || view::followed() ? "" : map_layer::centeredAirport();
  lv_obj_set_hidden(followLabel, !view::followed());
  if (view::followed()) {
    char values[64];
    formatFollowed(values, sizeof(values), "\n");
    lv_label_set_text(followLabel, values);
    lv_obj_set_style_text_color(followLabel, lv_color_hex(view::lost() ? t.textMuted : t.text), 0);
  }
  lv_label_set_text_fmt(statusLabel, "%s%s%s", code, code[0] ? "\n" : "", buf);
  lv_obj_set_style_text_color(statusLabel,
                              lv_color_hex(problem ? t.aircraft : t.textMuted), 0);
}

void updatePanel() {
  const bool visible = selected[0] != 0;
  lv_obj_set_hidden(panel, !visible);
  const auto* followed = view::followed();
  lv_obj_set_hidden(followButton,
                    !visible || (followed && !strcmp(followed->aircraft.hex, selected)));
  lv_obj_set_hidden(starButton, !visible);
  if (!visible) return;
  const Aircraft* a = &selectedData;
  const bool known = favorites::match(a->callsign, a->registration) != nullptr;
  if (known != lv_obj_has_state(starButton, LV_STATE_CHECKED)) {
    if (known) lv_obj_add_state(starButton, LV_STATE_CHECKED);
    else lv_obj_remove_state(starButton, LV_STATE_CHECKED);
    lv_obj_invalidate(starButton);
  }
  const geo::Offset o = currentOffset(*a);
  int bearing = int(lroundf(atan2f(o.east, o.north) / geo::kDegToRad));
  if (bearing < 0) bearing += 360;
  char altitude[16];
  if (a->onGround) {
    snprintf(altitude, sizeof(altitude), "%s", text::kGround);
  } else if (a->hasAltitude) {
    snprintf(altitude, sizeof(altitude), "%d ft", int(a->altitudeFt));
  } else {
    snprintf(altitude, sizeof(altitude), "? ft");
  }
  char buf[320];
  // With a route the type moves up to make room.
  const auto* route = route_info::of(*a);
  char middle[128];
  if (route) {
    snprintf(middle, sizeof(middle), "  %s\n%s %s\n%s", kindOf(*a), text::kProbably, route->codes, route->cities);
  } else {
    snprintf(middle, sizeof(middle), "\n%s", kindOf(*a));
  }
  snprintf(buf, sizeof(buf), "%s  %s%s\n%s  %+d ft/min\n%d kt  %03d°   %.1f NM / %03d°",
           a->callsign[0] ? a->callsign : a->hex, a->registration, middle, altitude,
           a->verticalRate, int(a->speedKt), int(a->track), o.distance(), bearing);
  lv_label_set_text(panelLabel, buf);
}

constexpr uint32_t kYellow = 0xFFD23F;

// Red and large, or yellow and small; the area for the finger stays large enough.
bool alarmShown = true;
void showAlarm(bool alarm) {
  alarmShown = alarm;
  lv_obj_t* label = lv_obj_get_child(emergencyButton, 0);
  lv_obj_set_size(emergencyButton, alarm ? 60 : 44, alarm ? 44 : 26);
  lv_obj_set_ext_click_area(emergencyButton, alarm ? 0 : 9);
  lv_obj_set_style_bg_color(emergencyButton, lv_color_hex(alarm ? theme::current().alert : kYellow), 0);
  lv_obj_set_style_text_color(label, alarm ? lv_color_white() : lv_color_black(), 0);
  lv_obj_set_style_text_font(label, alarm ? LV_FONT_DEFAULT : &lv_font_montserrat_12, 0);
}

void refresh() {
  static const AircraftList nothing(0);
  const auto* followed = view::followed();
  Aircraft followedData;
  bool followedSeen = false, selectedSeen = false;
  client->withData([&](const AircraftList& aircraft, const AdsbClient::Status& s) {
    status = s;
    const bool stale = status.hasData && millis() - status.receivedMs > kStaleMs;
    for (size_t i = 0; !stale && i < aircraft.size(); ++i) {
      const Aircraft a = aircraft.get(i);
      if (followed && !strcmp(a.hex, followed->aircraft.hex)) {
        followedData = a;
        followedSeen = true;
      }
      if (selected[0] && !strcmp(a.hex, selected)) {
        selectedData = a;
        selectedSeen = true;
      }
    }
  });
  if (!selectedSeen) selected[0] = 0;
  view::keep(selected);  // even if it leaves the altitude band
  view::update(followedSeen ? &followedData : nullptr, status.receivedMs);
  const auto& now = view::active();
  map_layer::update(now, kCenterX, kCenterY, kMapW, kScreenH, kRadius / now.rangeNm);
#if CYD_DEBUG
  const uint32_t start = micros();
#endif
  client->withData([&](const AircraftList& aircraft, const AdsbClient::Status& s) {
    status = s;
    const bool stale = status.hasData && millis() - status.receivedMs > kStaleMs;
    dataFull = !stale && aircraft.size() >= kMaxAircraft;
    updatePlots(stale ? nothing : aircraft);
  });
  placeNames();
#if CYD_DEBUG
  layoutMicros = micros() - start;
#endif
  updatePanel();
  updateStatus();
  const auto* f = view::followed();
  // Red and large if there is a new one, then yellow and small as long as one is active. While a single
  // aircraft is followed only the red one is worth the place.
  const auto emergencies = emergency_view::count();
  const bool alarm = emergencies.unseen > 0;
  lv_obj_set_hidden(emergencyButton, !alarm && (!emergencies.all || (f && f->only)));
  lv_obj_set_hidden(powerButton, !power_watch::weak());
  lv_obj_set_hidden(updateButton, !updater::notice());
  int buttonY = view::followed() ? kFollowH + 1 : 34;
  for (lv_obj_t* b : {emergencyButton, powerButton, updateButton}) {
    if (lv_obj_is_hidden(b)) continue;
    lv_obj_set_y(b, buttonY);
    buttonY += b == emergencyButton && !alarm ? 36 : 48;
  }
  if (!lv_obj_is_hidden(emergencyButton)) {
    lv_obj_t* label = lv_obj_get_child(emergencyButton, 0);
    char s[16];
    snprintf(s, sizeof(s), LV_SYMBOL_WARNING " %d", emergencies.all);
    if (strcmp(lv_label_get_text(label), s)) lv_label_set_text(label, s);
    if (alarm != alarmShown) showAlarm(alarm);
  }
  lv_obj_set_hidden(homeButton, !view::moved() || scaleOpen());
  lv_obj_invalidate(canvas);
}

// ---- Actions ------------------------------------------------------------

// List to choose from if several aircraft overlap under the finger. It keeps the
// aircraft themselves, because they move on meanwhile.
constexpr int kMaxChoices = 6;
constexpr float kUnclearPixels = 17;  // largest error in the finger test
constexpr float kClearDistance = 10;
Aircraft choice[kMaxChoices];
int choiceCount = 0;

void buildChoice(lv_obj_t* screen) {
  ui::addHeader(screen, text::kChooseAircraft);
  lv_obj_t* list = screens::addList(screen);
  for (int i = 0; i < choiceCount; ++i) {
    const Aircraft& a = choice[i];
    char buf[48], level[16] = "";
    if (a.onGround) {
      snprintf(level, sizeof(level), "%s", text::kGround);
    } else if (a.hasAltitude) {
      snprintf(level, sizeof(level), "FL%03d", int(constrain(a.altitudeFt / 100, 0L, 999L)));
    }
    snprintf(buf, sizeof(buf), "%.10s  %.18s  %.15s", nameOf(a), kindOf(a), level);
    screens::addEntry(
        list, LV_SYMBOL_GPS, buf,
        [](lv_event_t* e) {
          const int k = int(intptr_t(lv_event_get_user_data(e)));
          snprintf(selected, sizeof(selected), "%s", choice[k].hex);
          ui::back();
        },
        reinterpret_cast<void*>(intptr_t(i)));
  }
}

// Moving the map: the point under the finger stays there.
constexpr int kDragPixels = 14;  // less is a tap
struct Drag {
  bool active = false, changed = false;
  lv_point_t start;
  float lat, lon;
} drag;

void onDrag(lv_event_t* e) {
  const auto code = lv_event_get_code(e);
  lv_point_t at;
  lv_indev_get_point(lv_indev_active(), &at);
  if (code == LV_EVENT_PRESSED) {
    drag = {};
    drag.start = at;
    drag.lat = view::active().lat;
    drag.lon = view::active().lon;
    return;
  }
  if (code == LV_EVENT_PRESSING) {
    const int dx = at.x - drag.start.x, dy = at.y - drag.start.y;
    if (view::followed() || (!drag.active && dx * dx + dy * dy < kDragPixels * kDragPixels)) return;
    drag.active = drag.changed = true;
    const float degrees = view::active().rangeNm / kRadius / 60;  // per pixel
    view::move(drag.lat + dy * degrees,
               drag.lon - dx * degrees / std::max(0.05f, cosf(drag.lat * geo::kDegToRad)));
    return;
  }
  if (drag.active) view::moveDone();  // released or lost
}

void onTap(lv_event_t*) {
  if (drag.active) return;  // the end of a movement
  if (scaleOpen()) closeScale();
  lv_point_t at;
  lv_indev_get_point(lv_indev_active(), &at);
  // Everything the finger could have meant, the nearest first. A symbol right
  // under the finger is preferred to a label that happens to be there too.
  constexpr float kSymbolPreference = 6;
  bool insideLabel = false;
  float nearestSymbol = kTouchRadius;
  auto distanceTo = [&](const Plot& p) {
    float d = hypotf(p.x - at.x, p.y - at.y);
    nearestSymbol = std::min(nearestSymbol, d);
    if (p.label >= 0) {
      const int dx = std::max<int>({int(p.labelX - at.x), 0, int(at.x - (p.labelX + p.labelW))});
      const int dy = std::max<int>({int(p.labelY - at.y), 0, int(at.y - (p.labelY + p.labelH))});
      const float toLabel = hypotf(dx, dy);
      if (toLabel == 0) insideLabel = true;
      if (toLabel <= kLabelMargin) d = std::min(d, toLabel + kSymbolPreference);
    }
    return d;
  };
  // Parked aircraft are only dots at larger ranges: not meant if others are near.
  bool ignoreGround = false;
  if (!showsGroundFully()) {
    for (int i = 0; i < plotCount; ++i) {
      ignoreGround = ignoreGround || (!plots[i].onGround && distanceTo(plots[i]) < kTouchRadius);
    }
    insideLabel = false;
    nearestSymbol = kTouchRadius;
  }
  struct Hit {
    float distance;
    uint32_t id;
  };
  Hit hits[kMaxChoices];
  int count = 0;
  Hit other = {kTouchRadius, 0};  // nearest vehicle or fixed station: never in the list
  for (int i = 0; i < plotCount; ++i) {
    if (ignoreGround && plots[i].onGround) continue;
    const Hit h = {distanceTo(plots[i]), plots[i].id};
    if (h.distance >= kTouchRadius) continue;
    if (!isAircraft(Shape(plots[i].shape))) {
      if (h.distance < other.distance) other = h;
      continue;
    }
    if (count == kMaxChoices && h.distance >= hits[count - 1].distance) continue;
    int k = count < kMaxChoices ? count++ : count - 1;
    for (; k > 0 && hits[k - 1].distance > h.distance; --k) hits[k] = hits[k - 1];
    hits[k] = h;
  }
  // They are chosen if no aircraft is near, or if their label was tapped.
  if (other.distance < kTouchRadius && (!count || other.distance + 12 < hits[0].distance)) {
    hits[0] = other;
    count = 1;
  }
  // Labels never overlap, so a tap inside of one is clear.
  const bool clear = insideLabel && nearestSymbol > kClearDistance;
  int choices = count ? 1 : 0;
  while (!clear && choices < count && hits[choices].distance <= hits[0].distance + kUnclearPixels) {
    ++choices;
  }

  selected[0] = 0;
  choiceCount = 0;
  client->withData([&](const AircraftList& aircraft, const AdsbClient::Status&) {
    for (int k = 0; k < choices; ++k) {
      for (size_t i = 0; i < aircraft.size(); ++i) {
        const Aircraft a = aircraft.get(i);
        if (idOf(a.hex) != hits[k].id) continue;
        choice[choiceCount++] = a;
        break;
      }
    }
  });
  if (choiceCount > 1) {
    ui::open(buildChoice);
    return;
  }
  if (choiceCount == 1) snprintf(selected, sizeof(selected), "%s", choice[0].hex);
  refresh();
}

void changeRange(int step) {
  using settings::kRanges;
  constexpr int kCount = sizeof(kRanges) / sizeof(kRanges[0]);
  auto cfg = view::active();
  int i = 0;
  while (i < kCount - 1 && kRanges[i] < cfg.rangeNm) ++i;
  // A range that was typed may be between two of the list.
  if (step > 0 && kRanges[i] != cfg.rangeNm) step = 0;
  cfg.rangeNm = kRanges[constrain(i + step, 0, kCount - 1)];
  view::change(cfg);
  ui::rebuild();
}

// ---- Legend -------------------------------------------------------------

enum class Sample { Title, Symbol, Ground, Selected, Favorite, Emergency, Ring, Note,
                    Runway, Taxiway, Terminal, Building, Gate, Shore, River, Border, City, Chosen };
struct LegendRow {
  Sample sample;
  Shape shape;
  const char* text;
};
constexpr LegendRow kLegend[] = {
    {Sample::Title, Shape::Unknown, text::kLegendLabel},
    {Sample::Note, Shape::Unknown, text::kLegendLabelText},
    {Sample::Title, Shape::Unknown, text::kLegendFlying},
    {Sample::Symbol, Shape::Heavy, text::kLegendHeavy},
    {Sample::Symbol, Shape::Large, text::kLegendLarge},
    {Sample::Symbol, Shape::Small, text::kLegendSmall},
    {Sample::Symbol, Shape::Light, text::kLegendLight},
    {Sample::Symbol, Shape::Helicopter, text::kLegendHelicopter},
    {Sample::Symbol, Shape::Glider, text::kLegendGlider},
    {Sample::Symbol, Shape::Balloon, text::kLegendBalloon},
    {Sample::Symbol, Shape::Drone, text::kLegendDrone},
    {Sample::Title, Shape::Unknown, text::kLegendOnGround},
    {Sample::Ground, Shape::Large, text::kLegendGround},
    {Sample::Ground, Shape::Vehicle, text::kVehicle},
    {Sample::Ground, Shape::RescueVehicle, text::kRescueVehicle},
    {Sample::Ground, Shape::Tower, text::kTower},
    {Sample::Note, Shape::Unknown, text::kLegendDots},
    {Sample::Title, Shape::Unknown, text::kLegendColors},
    {Sample::Selected, Shape::Large, text::kLegendSelected},
    {Sample::Favorite, Shape::Large, text::kLegendFavorite},
    {Sample::Emergency, Shape::Large, text::kLegendEmergency},
    {Sample::Title, Shape::Unknown, text::kLegendMap},
    {Sample::Ring, Shape::Unknown, text::kLegendRings},
    {Sample::Runway, Shape::Unknown, text::kLegendRunway},
    {Sample::Taxiway, Shape::Unknown, text::kLegendTaxiway},
    {Sample::Terminal, Shape::Unknown, text::kLegendTerminal},
    {Sample::Building, Shape::Unknown, text::kLegendBuilding},
    {Sample::Gate, Shape::Unknown, text::kLegendGate},
    {Sample::Shore, Shape::Unknown, text::kLegendShore},
    {Sample::River, Shape::Unknown, text::kLegendRiver},
    {Sample::Border, Shape::Unknown, text::kLegendBorder},
    {Sample::City, Shape::Unknown, text::kLegendCity},
    {Sample::Chosen, Shape::Unknown, text::kLegendChosen},
};
constexpr int kLegendRowH = 24, kLegendX = 26;

int legendHeight(const LegendRow& r) {
  if (r.sample >= Sample::Runway && !map_layer::available()) return 0;
  if (r.text == text::kLegendLabelText) return 56;  // three lines
  return r.sample == Sample::Note ? 40 : r.sample == Sample::Title ? 28 : kLegendRowH;
}

// Draws the samples with the same functions as the radar.
void drawLegend(lv_event_t* e) {
  lv_layer_t* layer = lv_event_get_layer(e);
  lv_area_t area;
  lv_obj_get_coords(lv_event_get_target_obj(e), &area);
  const Theme& t = theme::current();
  int top = area.y1;
  for (const auto& r : kLegend) {
    const int x = area.x1 + kLegendX, y = top + legendHeight(r) / 2;
    if (!legendHeight(r)) continue;
    top += legendHeight(r);
    if (y < layer->_clip_area.y1 - 15 || y > layer->_clip_area.y2 + 15) continue;
    const uint32_t color = r.sample == Sample::Ground      ? t.textMuted
                           : r.sample == Sample::Selected  ? t.primary
                           : r.sample == Sample::Favorite  ? t.favorite
                           : r.sample == Sample::Emergency ? t.alert
                                                           : theme::aircraftColor();
    switch (r.sample) {
      case Sample::Title:
      case Sample::Note: break;
      case Sample::Runway:
        drawLine(layer, x - 13, y - 2, x + 13, y - 2, t.runway);
        drawLine(layer, x - 13, y + 2, x + 13, y + 2, t.runway);
        break;
      case Sample::Taxiway:
        drawLine(layer, x - 13, y, x + 13, y, t.taxiway);
        drawText(layer, x - 5, y - 7, "L", t.taxiName);
        break;
      case Sample::Terminal:
      case Sample::Building: {
        const uint32_t outline = r.sample == Sample::Terminal ? t.terminal : t.building;
        drawLine(layer, x - 11, y - 6, x + 11, y - 6, outline);
        drawLine(layer, x + 11, y - 6, x + 11, y + 6, outline);
        drawLine(layer, x + 11, y + 6, x - 11, y + 6, outline);
        drawLine(layer, x - 11, y + 6, x - 11, y - 6, outline);
        break;
      }
      case Sample::Gate:
        for (int k = -8; k <= 8; k += 8) drawLine(layer, x + k, y, x + k + 1, y, t.gate);
        break;
      case Sample::Shore:
        drawLine(layer, x - 13, y, x + 13, y, t.land);
        drawLine(layer, x - 13, y + 1, x + 13, y + 1, t.water);
        break;
      case Sample::River: drawLine(layer, x - 13, y, x + 13, y, t.river); break;
      case Sample::Border:
        for (int k = -13; k < 13; k += 7) drawLine(layer, x + k, y, x + k + 3, y, t.border);
        break;
      case Sample::City:
        Pixels(layer, t.city).square(x - 16, y, 1);
        drawText(layer, x - 11, y - 7, "Paris", t.city);
        break;
      case Sample::Chosen:
        drawCircle(layer, x, y, 4, t.city, false);
        Pixels(layer, t.city).square(x, y, 1);
        break;
      case Sample::Ring:
        drawCircle(layer, x, y, 9, theme::ringColor(), false);
        drawCircle(layer, x, y, 4, theme::ringColor(), false);
        break;
      default:
        if (r.sample == Sample::Selected) drawCircle(layer, x, y, 12, t.primary, false);
        drawSymbol(layer, x, y, r.shape, true, 30, color);
    }
  }
}

// A small radar with one aircraft of each color that can appear.
void drawPreview(lv_event_t* e) {
  lv_layer_t* layer = lv_event_get_layer(e);
  lv_area_t area;
  lv_obj_get_coords(lv_event_get_target_obj(e), &area);
  const Theme& t = theme::current();
  const int x = (area.x1 + area.x2) / 2, y = (area.y1 + area.y2) / 2;
  const int r = lv_area_get_width(&area) / 2 - 3;
  drawCircle(layer, x, y, r, theme::ringColor(), false);
  drawCircle(layer, x, y, r / 2, theme::ringColor(), false);
  const struct {
    int x, y, track;
    Shape shape;
    uint32_t color;
  } samples[] = {{-22, -26, 60, Shape::Large, theme::aircraftColor()},
                 {24, -14, 200, Shape::Heavy, theme::aircraftColor()},
                 {-26, 12, 330, Shape::Small, theme::aircraftColor()},
                 {18, 28, 120, Shape::Large, t.favorite},
                 {0, 2, 250, Shape::Large, t.textMuted}};
  for (const auto& s : samples) drawSymbol(layer, x + s.x, y + s.y, s.shape, true, s.track, s.color);
}

// ---- Button bar ---------------------------------------------------------

// The bar shows only what is needed at the moment.
enum class Bar { Main, Altitude };
Bar bar = Bar::Main;

void setBar(Bar b) {
  bar = b;
  view::allAltitudes(b == Bar::Altitude);
  if (b == Bar::Altitude) selected[0] = 0;  // the details would be in the way
  ui::rebuild();
}

lv_obj_t* addBarButton(lv_obj_t* screen, int y, int height, const char* label, lv_event_cb_t cb,
                       const lv_font_t* font = LV_FONT_DEFAULT) {
  lv_obj_t* b = ui::addButton(screen, label, cb);
  lv_obj_set_size(b, kBarW - 3, height);
  lv_obj_align(b, LV_ALIGN_TOP_RIGHT, 0, y);
  lv_obj_set_style_pad_all(b, 0, 0);
  lv_obj_set_style_text_font(b, font, 0);
  lv_obj_set_style_text_align(b, LV_TEXT_ALIGN_CENTER, 0);
  return b;
}

// ---- Altitude scale ----
// Covers a strip of the map while it is open. Handles and the band between them follow the
// finger, the aircraft at once, too; a tap opens the page to type the limits.
constexpr int kScaleW = 96, kScaleX = kScreenW - kScaleW, kScaleH = 198;
constexpr int kScaleTop = 13, kScaleBottom = kScaleH - 13, kTrackX = kScaleX + 66;
constexpr float kScaleStep = float(kScaleBottom - kScaleTop) / band::kLastPosition;
struct {
  bool held = false, moving = false, changed = false;
  band::Part part;
  int startY, startLow, startHigh, low, high;
  float offset;  // from the finger to the handle at the beginning
} scale;
lv_obj_t* scaleValue = nullptr;  // large, beside the finger

int scaleY(int level) { return lroundf(kScaleBottom - band::position(level) * kScaleStep); }

void drawScale(lv_event_t* e) {
  lv_layer_t* layer = lv_event_get_layer(e);
  const Theme& t = theme::current();
  const int low = scale.held ? scale.low : view::active().minFl, high = scale.held ? scale.high : view::active().maxFl;
  auto rect = [&](int x0, int y0, int x1, int y1, uint32_t color, int radius) {
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = lv_color_hex(color);
    d.radius = radius;
    const lv_area_t area = {x0, y0, x1, y1};
    lv_draw_rect(layer, &d, &area);
  };
  rect(kTrackX - 4, kScaleTop, kTrackX + 4, kScaleBottom, t.background, 4);
  rect(kTrackX - 4, scaleY(high), kTrackX + 4, scaleY(low), t.primary, 4);
  for (int p = 0; p <= band::kLastPosition; ++p) {
    const int level = p == 0 ? band::kGround : p == band::kLastPosition ? band::kUnlimited : (p - 1) * band::kStep;
    char s[8];
    if (level == band::kGround) strcpy(s, "GND");
    else snprintf(s, sizeof(s), level >= band::kUnlimited ? ">400" : "%d", level);
    drawText(layer, kTrackX - 16 - textWidth(s), scaleY(level) - 7, s, level >= low && level <= high ? t.text : t.textMuted);
    map_layer::finishDrawing(layer);
  }
  for (int level : {low, high}) {
    drawCircle(layer, kTrackX, scaleY(level), 11, t.surface, true);
    drawCircle(layer, kTrackX, scaleY(level), 10, t.text, true);
  }
}

void showScaleValue(int y) {
  char low[16], high[16];
  screens::formatFl(low, sizeof(low), scale.low);
  screens::formatFl(high, sizeof(high), scale.high);
  if (scale.part == band::Part::Both) {
    lv_label_set_text_fmt(scaleValue, "%s\n%s", high, low);
  } else {
    lv_label_set_text(scaleValue, scale.part == band::Part::Upper ? high : low);
  }
  lv_obj_update_layout(scaleValue);
  const int h = lv_obj_get_height(scaleValue);
  lv_obj_set_pos(scaleValue, kScaleX - 6 - lv_obj_get_width(scaleValue), constrain(y - h / 2, 2, kScreenH - h - 2));
}

void onScale(lv_event_t* e) {
  lv_point_t at;
  lv_indev_get_point(lv_indev_active(), &at);
  switch (lv_event_get_code(e)) {
    case LV_EVENT_PRESSED: {
      const auto& cfg = view::active();
      scale = {};
      scale.held = true;
      scale.startY = at.y;
      scale.low = scale.startLow = cfg.minFl;
      scale.high = scale.startHigh = cfg.maxFl;
      const float finger = (kScaleBottom - at.y) / kScaleStep;
      scale.part = band::grabbed(cfg.minFl, cfg.maxFl, finger, kScaleStep);
      // Far outside of the band the handle comes to the finger.
      const float handle = band::position(scale.part == band::Part::Lower ? cfg.minFl : cfg.maxFl);
      if (scale.part != band::Part::Both && fabsf(finger - handle) * kScaleStep > 16) scale.offset = finger - handle;
      break;
    }
    case LV_EVENT_PRESSING: {
      if (!scale.held || (!scale.moving && abs(at.y - scale.startY) < 5)) return;
      const bool first = !scale.moving;
      scale.moving = true;
      // Both together: from the beginning. A single handle: the other one stays where it was
      // pushed to.
      int low = scale.part == band::Part::Upper ? scale.low : scale.startLow;
      int high = scale.part == band::Part::Lower ? scale.high : scale.startHigh;
      band::drag(scale.part, (scale.startY - at.y) / kScaleStep + scale.offset, low, high);
      if (!first && low == scale.low && high == scale.high) return;
      scale.low = low;
      scale.high = high;
      scale.changed = true;
      lv_obj_set_hidden(scaleValue, false);
      showScaleValue(at.y);
      lv_obj_invalidate(lv_event_get_target_obj(e));
      break;
    }
    default: {  // released or lost
      const bool tapped = scale.held && !scale.moving && lv_event_get_code(e) == LV_EVENT_RELEASED;
      if (scale.held && scale.moving) {
        auto cfg = view::active();
        cfg.minFl = scale.low;
        cfg.maxFl = scale.high;
        view::change(cfg);  // stored only now
      }
      scale.held = scale.moving = false;
      lv_obj_set_hidden(scaleValue, true);
      lv_obj_invalidate(lv_event_get_target_obj(e));
      if (tapped) ui::open(screens::altitude);
    }
  }
}

bool scaleOpen() { return bar == Bar::Altitude; }
void closeScale() { setBar(Bar::Main); }
void shownBand(int& low, int& high) {
  low = scale.held ? scale.low : view::active().minFl;
  high = scale.held ? scale.high : view::active().maxFl;
}

void buildScale(lv_obj_t* screen) {
  scale = {};
  lv_obj_t* back = lv_obj_create(screen);  // black edge towards the map
  lv_obj_remove_style_all(back);
  lv_obj_set_style_bg_color(back, lv_color_hex(theme::current().background), 0);
  lv_obj_set_style_bg_opa(back, LV_OPA_COVER, 0);
  lv_obj_set_size(back, kScaleW + 2, kScreenH);
  lv_obj_set_pos(back, kScaleX - 2, 0);
  lv_obj_t* panel = lv_obj_create(screen);
  lv_obj_remove_style_all(panel);
  lv_obj_set_style_bg_color(panel, lv_color_hex(theme::current().surface), 0);
  lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(panel, 4, 0);
  lv_obj_set_size(panel, kScaleW, kScaleH);
  lv_obj_set_pos(panel, kScaleX, 0);
  lv_obj_set_scrollable(panel, false);
  lv_obj_add_event_cb(panel, drawScale, LV_EVENT_DRAW_MAIN_END, nullptr);
  for (auto code : {LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST}) {
    lv_obj_add_event_cb(panel, onScale, code, nullptr);
  }
  auto button = [&](int x, const char* label, lv_event_cb_t cb) {
    lv_obj_t* b = ui::addButton(screen, label, cb);
    lv_obj_set_size(b, 47, kScreenH - kScaleH - 3);
    lv_obj_set_pos(b, x, kScaleH + 3);
    lv_obj_set_style_pad_all(b, 0, 0);
  };
  button(kScaleX, text::kAll, [](lv_event_t*) {
    auto cfg = view::active();
    cfg.minFl = band::kGround;
    cfg.maxFl = band::kUnlimited;
    view::change(cfg);
    ui::rebuild();
  });
  button(kScaleX + 49, LV_SYMBOL_OK, [](lv_event_t*) { setBar(Bar::Main); });
  scaleValue = lv_label_create(screen);
  lv_obj_set_style_bg_color(scaleValue, lv_color_hex(theme::current().primary), 0);
  lv_obj_set_style_bg_opa(scaleValue, LV_OPA_COVER, 0);
  lv_obj_set_style_text_color(scaleValue, lv_color_white(), 0);
  lv_obj_set_style_radius(scaleValue, 5, 0);
  lv_obj_set_style_pad_all(scaleValue, 7, 0);
  lv_obj_set_hidden(scaleValue, true);
}

void buildBar(lv_obj_t* screen) {
  const auto& cfg = view::active();
  const lv_font_t* const small = &lv_font_montserrat_12;
  char low[16], high[16], buf[40];
  screens::formatFl(low, sizeof(low), cfg.minFl);
  screens::formatFl(high, sizeof(high), cfg.maxFl);
  // The bar is narrow.
  if (cfg.maxFl >= band::kUnlimited) snprintf(high, sizeof(high), ">%d", band::kTop);

  if (bar == Bar::Altitude) {
    buildScale(screen);
    return;
  }

  constexpr int kSlot = 40;
  if (view::followed()) {
    addBarButton(screen, 0, kSlot - 2, LV_SYMBOL_LEFT, [](lv_event_t*) {
      view::stopFollowing();
      selected[0] = 0;
      ui::rebuild();
    });
  } else {
    addBarButton(screen, 0, kSlot - 2, LV_SYMBOL_SETTINGS,
                 [](lv_event_t*) { ui::open(screens::settings); });
  }
  lv_obj_t* star = addBarButton(screen, kSlot, kSlot - 2, "",
                                [](lv_event_t*) { ui::open(screens::favoriteList); });
  lv_obj_add_event_cb(star, drawStar, LV_EVENT_DRAW_MAIN_END, nullptr);
  snprintf(buf, sizeof(buf), "%s\n%s", high, cfg.minFl == cfg.maxFl ? text::kOnly : low);
  addBarButton(screen, 2 * kSlot, kSlot - 2, buf, [](lv_event_t*) { setBar(Bar::Altitude); },
               small);
  addBarButton(screen, 3 * kSlot, kSlot - 2, LV_SYMBOL_PLUS,
               [](lv_event_t*) { changeRange(settings::plusZoomsIn() ? -1 : 1); });
  screens::formatRange(buf, sizeof(buf), cfg.rangeNm);
  addBarButton(screen, 4 * kSlot, kSlot - 2, buf, [](lv_event_t*) { ui::open(rangeTable); }, small);
  addBarButton(screen, 5 * kSlot, kSlot, LV_SYMBOL_MINUS,
               [](lv_event_t*) { changeRange(settings::plusZoomsIn() ? 1 : -1); });
}

}  // namespace

lv_obj_t* addPreview(lv_obj_t* parent) {
  lv_obj_t* o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_add_event_cb(o, drawPreview, LV_EVENT_DRAW_MAIN_END, nullptr);
  return o;
}

// The altitude scale in small: a band with two handles.
void drawScaleIcon(lv_event_t* e) {
  lv_layer_t* layer = lv_event_get_layer(e);
  lv_area_t area;
  lv_obj_get_coords(lv_event_get_target_obj(e), &area);
  const int x = (area.x1 + area.x2) / 2, y = (area.y1 + area.y2) / 2;
  const Theme& t = theme::current();
  for (int dx = -1; dx <= 1; ++dx) drawLine(layer, x + dx, y - 8, x + dx, y + 8, t.primary);
  drawCircle(layer, x, y - 8, 4, t.text, true);
  drawCircle(layer, x, y + 8, 4, t.text, true);
}

void powerInfo(lv_obj_t* screen) {
  ui::addHeader(screen, text::kWeakPower);
  lv_obj_t* label = lv_label_create(screen);
  lv_obj_set_width(label, kScreenW - 24);
  lv_label_set_text(label, text::kWeakPowerText);
  lv_obj_align(label, LV_ALIGN_TOP_LEFT, 12, ui::kHeaderHeight + 14);
  lv_obj_t* b = ui::addButton(screen, text::kUnderstood, [](lv_event_t*) {
    power_watch::dismiss();
    ui::home();
  });
  lv_obj_set_size(b, 296, 46);
  lv_obj_align(b, LV_ALIGN_BOTTOM_MID, 0, -10);
}

void help(lv_obj_t* screen) {
  ui::addHeader(screen, text::kHelp);
  lv_obj_t* b = ui::addButton(screen, text::kLegend, [](lv_event_t*) { ui::open(legend); });
  lv_obj_set_size(b, 84, ui::kHeaderHeight);
  lv_obj_align(b, LV_ALIGN_TOP_RIGHT, 0, 0);
  lv_obj_set_style_pad_all(b, 0, 0);
  lv_obj_t* list = screens::addList(screen);
  for (const auto& h : text::kHelpEntries) {
    lv_obj_t* row = lv_obj_create(list);
    lv_obj_remove_style_all(row);
    lv_obj_set_width(row, lv_pct(100));
    lv_obj_set_clickable(row, false);
    const int left = h.icon[0] ? 36 : 0;
    if (h.icon[0]) {
      const bool star = !strcmp(h.icon, "star"), scale = !strcmp(h.icon, "scale");
      lv_obj_t* icon = lv_label_create(row);
      lv_label_set_text(icon, star || scale ? "" : h.icon);
      lv_obj_set_size(icon, 28, 26);
      lv_obj_set_pos(icon, 0, 4);
      lv_obj_set_style_text_align(icon, LV_TEXT_ALIGN_CENTER, 0);
      if (star || scale) lv_obj_add_event_cb(icon, star ? drawStar : drawScaleIcon, LV_EVENT_DRAW_MAIN_END, nullptr);
    }
    lv_obj_t* title = lv_label_create(row);
    lv_label_set_text(title, h.title);
    lv_obj_set_pos(title, left, 2);
    lv_obj_t* body = lv_label_create(row);
    lv_obj_set_style_text_font(body, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(body, lv_color_hex(theme::current().textMuted), 0);
    lv_obj_set_width(body, 300 - left);
    lv_label_set_text(body, h.body);
    lv_obj_set_pos(body, left, 23);
    lv_obj_update_layout(body);
    lv_obj_set_height(row, 23 + lv_obj_get_height(body) + 6);
  }
}

void legend(lv_obj_t* screen) {
  ui::addHeader(screen, text::kLegend);
  lv_obj_t* page = lv_obj_create(screen);
  lv_obj_remove_style_all(page);
  lv_obj_set_size(page, kScreenW, kScreenH - ui::kHeaderHeight - 2);
  lv_obj_align(page, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_t* content = lv_obj_create(page);
  lv_obj_remove_style_all(content);
  lv_obj_set_width(content, kScreenW);
  lv_obj_set_clickable(content, false);
  lv_obj_add_event_cb(content, drawLegend, LV_EVENT_DRAW_MAIN, nullptr);
  int y = 0;
  for (const auto& r : kLegend) {
    if (!legendHeight(r)) continue;
    lv_obj_t* label = lv_label_create(content);
    const bool wide = r.sample == Sample::Title || r.sample == Sample::Note;
    lv_label_set_text(label, r.text);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_14, 0);
    lv_obj_set_width(label, wide ? kScreenW - 20 : kScreenW - 60);
    lv_obj_set_pos(label, wide ? 10 : 52, y + (r.sample == Sample::Title ? 9 : 4));
    if (r.sample == Sample::Title) {
      lv_obj_set_style_text_color(label, lv_color_hex(theme::current().textMuted), 0);
    }
    y += legendHeight(r);
  }
  lv_obj_set_height(content, y + 10);
}

// All ranges at a glance.
void formatFollowed(char* out, size_t size, const char* separator) {
  const auto* f = view::followed();
  if (!f) {
    if (size) out[0] = 0;
    return;
  }
  const Aircraft& a = f->aircraft;
  char altitude[24] = "?", direction[16] = "";
  if (a.onGround) {
    strcpy(altitude, "GND");
  } else if (a.hasAltitude) {
    const int n = snprintf(altitude, sizeof(altitude), "%d", int(a.altitudeFt));
    if (a.verticalRate) snprintf(altitude + n, sizeof(altitude) - n, " %+d", a.verticalRate);
  }
  // Over the ground like the symbol and the details, not the heading.
  if (a.hasTrack) snprintf(direction, sizeof(direction), "TRK %03d", a.track ? int(a.track) : 360);
  snprintf(out, size, "GS %d%sALT %s%s%s", int(a.speedKt), separator, altitude, separator, direction);
}

void rangeTable(lv_obj_t* screen) {
  char title[32], now[16];
  screens::formatRange(now, sizeof(now), view::active().rangeNm);
  snprintf(title, sizeof(title), "%s: %s", text::kRange, now);
  ui::addHeader(screen, title);
  // Any other value, with the rules of the MCDU page.
  screens::addNumberKey(screen, text::kRangeHint,
                        [](const char* s, double& nm) {
                          if (mcdu_entry::number(s, settings::kRanges[0], 99999, nm) != mcdu_entry::Result::Ok) return false;
                          nm = std::min(settings::kMaxRangeNm, roundf(float(nm) * 10) / 10);
                          return true;
                        },
                        [](double nm) {
                          auto cfg = view::active();
                          cfg.rangeNm = float(nm);
                          view::change(cfg);
                        }, false);
  int i = 0;
  for (const float& nm : settings::kRanges) {
    char buf[16];
    screens::formatRange(buf, sizeof(buf), nm);
    lv_obj_t* b = ui::addButton(screen, buf, [](lv_event_t* e) {
      auto cfg = view::active();
      cfg.rangeNm = *static_cast<const float*>(lv_event_get_user_data(e));
      view::change(cfg);
      ui::back();
    }, const_cast<float*>(&nm));
    lv_obj_set_size(b, 101, 52);
    lv_obj_align(b, LV_ALIGN_TOP_LEFT, 4 + i % 3 * 105, 54 + i / 3 * 58);
    if (nm == view::active().rangeNm) {
      lv_obj_set_style_bg_color(b, lv_color_hex(theme::current().primary), 0);
    }
    ++i;
  }
}

#if CYD_DEBUG
uint32_t layoutMicros = 0;
bool symbolTest = false;
void dump() {
  client->withData([](const AircraftList& aircraft, const AdsbClient::Status&) {
    for (int i = 0; i < plotCount; ++i) {
      for (size_t k = 0; k < aircraft.size(); ++k) {
        const Aircraft a = aircraft.get(k);
        if (idOf(a.hex) != plots[i].id) continue;
        Serial.printf("plane %d,%d %s %s\n", plots[i].x, plots[i].y, nameOf(a), a.registration);
      }
    }
  });
}
#endif

void begin(AdsbClient& c, WifiManager& w) {
  client = &c;
  net = &w;
}

void build(lv_obj_t* screen) {
  canvas = lv_obj_create(screen);
  lv_obj_remove_style_all(canvas);
  lv_obj_set_size(canvas, kMapW, kScreenH);
  lv_obj_set_scrollable(canvas, false);
  lv_obj_add_event_cb(canvas, onDraw, LV_EVENT_DRAW_MAIN, nullptr);
  for (auto code : {LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST}) {
    lv_obj_add_event_cb(canvas, onDrag, code, nullptr);
  }
  lv_obj_add_event_cb(canvas, onTap, LV_EVENT_CLICKED, nullptr);

  statusLabel = lv_label_create(screen);
  lv_obj_set_style_text_font(statusLabel, kLabelFont, 0);
  lv_obj_align(statusLabel, LV_ALIGN_TOP_LEFT, 4, 2);
  followLabel = lv_label_create(screen);
  lv_obj_set_style_text_font(followLabel, &lv_font_montserrat_14, 0);
  lv_obj_align(followLabel, LV_ALIGN_TOP_LEFT, 4, 18);
  sourceLabel = lv_label_create(screen);
  lv_label_set_text(sourceLabel, text::kSource);
  lv_obj_set_style_text_font(sourceLabel, kLabelFont, 0);
  lv_obj_set_style_text_color(sourceLabel, lv_color_hex(theme::current().textMuted), 0);
  lv_obj_align(sourceLabel, LV_ALIGN_BOTTOM_LEFT, 4, -2);
  clockLabel = lv_label_create(screen);
  lv_label_set_text(clockLabel, "");
  lv_obj_set_style_text_font(clockLabel, &lv_font_montserrat_14, 0);
  lv_obj_align(clockLabel, LV_ALIGN_BOTTOM_RIGHT, -(kScreenW - kMapW) - 3, -2);
  buildBar(screen);

  panel = lv_obj_create(screen);
  lv_obj_set_size(panel, 268, 98);
  lv_obj_align(panel, LV_ALIGN_BOTTOM_LEFT, 2, -2);
  lv_obj_set_style_pad_all(panel, 6, 0);
  lv_obj_set_style_radius(panel, 6, 0);
  lv_obj_set_style_border_width(panel, 0, 0);
  lv_obj_set_style_bg_color(panel, lv_color_hex(theme::current().surface), 0);
  lv_obj_set_style_text_color(panel, lv_color_hex(theme::current().text), 0);
  lv_obj_set_scrollable(panel, false);
  panelLabel = lv_label_create(panel);
  lv_obj_set_style_text_font(panelLabel, &lv_font_montserrat_14, 0);
  // Long names must not run below the buttons.
  lv_label_set_long_mode(panelLabel, LV_LABEL_LONG_MODE_CLIP);
  lv_obj_set_size(panelLabel, 209, 88);
  lv_obj_add_event_cb(
      panel,
      [](lv_event_t*) {
        selected[0] = 0;
        refresh();
      },
      LV_EVENT_CLICKED, nullptr);

  powerButton = ui::addButton(screen, LV_SYMBOL_CHARGE, [](lv_event_t*) { ui::open(powerInfo); });
  lv_obj_set_size(powerButton, 60, 44);
  lv_obj_align(powerButton, LV_ALIGN_TOP_LEFT, 0, 34);
  lv_obj_set_style_bg_color(powerButton, lv_color_hex(kYellow), 0);
  lv_obj_set_style_text_color(powerButton, lv_color_black(), 0);
  updateButton = ui::addButton(screen, LV_SYMBOL_DOWNLOAD, [](lv_event_t*) { ui::open(update_screen::build); });
  lv_obj_set_size(updateButton, 60, 44);
  lv_obj_align(updateButton, LV_ALIGN_TOP_LEFT, 0, 34);
  lv_obj_set_style_bg_color(updateButton, lv_color_hex(theme::current().primary), 0);
  lv_obj_set_style_text_color(updateButton, lv_color_white(), 0);
  lv_obj_set_hidden(updateButton, true);
  emergencyButton = ui::addButton(screen, "", [](lv_event_t*) { emergency_view::open(); });
  lv_obj_set_size(emergencyButton, 60, 44);
  lv_obj_align(emergencyButton, LV_ALIGN_TOP_LEFT, 0, view::followed() ? kFollowH + 1 : 34);
  lv_obj_set_style_pad_all(emergencyButton, 0, 0);
  showAlarm(true);

  homeButton = ui::addButton(screen, LV_SYMBOL_HOME, [](lv_event_t*) {
    view::backToRegular();
    selected[0] = 0;
    ui::rebuild();
  });
  lv_obj_set_size(homeButton, 44, 38);
  lv_obj_align(homeButton, LV_ALIGN_TOP_LEFT, kMapW - 46, 0);

  followButton = ui::addButton(screen, LV_SYMBOL_GPS, [](lv_event_t*) {
    if (!selected[0]) return;
    view::follow(selectedData, status.receivedMs);
    selected[0] = 0;
    ui::rebuild();
  });
  lv_obj_set_size(followButton, 46, 44);
  lv_obj_align(followButton, LV_ALIGN_BOTTOM_LEFT, 221, -52);
  lv_obj_set_style_bg_color(followButton, lv_color_hex(theme::current().primary), 0);

  starButton = ui::addButton(screen, "", [](lv_event_t*) {
    if (selected[0]) screens::saveAircraft(selectedData);
  });
  lv_obj_set_size(starButton, 46, 44);
  lv_obj_align(starButton, LV_ALIGN_BOTTOM_LEFT, 221, -5);
  lv_obj_add_event_cb(starButton, drawStar, LV_EVENT_DRAW_MAIN_END, nullptr);
  // The default style of a checked button would change its color.
  lv_obj_set_style_bg_color(starButton, lv_color_hex(theme::current().background), 0);
  lv_obj_set_style_bg_color(starButton, lv_color_hex(theme::current().background),
                            LV_STATE_CHECKED);

  refresh();
  ui::addTimer(screen, refresh, 1000);
  // While dragging, as often as the display can follow.
  ui::addTimer(screen, [] {
    if (!drag.changed && !scale.changed) return;
    drag.changed = scale.changed = false;
    refresh();
  }, 30);
}

}  // namespace radar_view
