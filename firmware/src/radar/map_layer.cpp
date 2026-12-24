// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
#include "radar/map_layer.hpp"

#include <Arduino.h>

#include <algorithm>
#include <memory>

#include "board/sd_card.hpp"
#include "card/layout.hpp"
#include "card/map.hpp"
#include "card/places.hpp"
#include "radar/geo.hpp"
#include "settings.hpp"
#include "ui/theme.hpp"

#if CYD_DEMO_CARD
extern const uint8_t kDemoAirports[] asm("_binary_card_files_demo_airports_bin_start");
extern const uint8_t kDemoAirportsEnd[] asm("_binary_card_files_demo_airports_bin_end");
extern const uint8_t kDemoLayout[] asm("_binary_card_files_demo_layout_bin_start");
extern const uint8_t kDemoLayoutEnd[] asm("_binary_card_files_demo_layout_bin_end");
#endif

namespace map_layer {
namespace {

// Data in the program memory, for trials without an SD card.
class FlashSource : public card::Source {
 public:
  FlashSource(const uint8_t* start, const uint8_t* end) : start_(start), size_(end - start) {}
  bool read(uint32_t offset, void* out, size_t size) override {
    if (offset >= size_) return false;
    const size_t n = std::min<size_t>(size, size_ - offset);
    memset(out, 0, size);
    memcpy(out, start_ + offset, n);
    return true;
  }

 private:
  const uint8_t* start_;
  size_t size_;
};

// Two words for each line, in the memory that only allows access to words:
// x0 (16) y0 (16), x1 (16) y1 (12) color (4).
constexpr int kMaxLines = 2000;
constexpr int kMaxNames = 24;
constexpr int kLargest = 4, kCityChoices = 10;

card::Places airports;
card::Layout layout;
card::Map map;
card::Places places;
uint32_t* lines = nullptr;
bool ready = false;
int lineCount = 0, dropped = 0;
bool layoutShown = false;
Name nameList[kMaxNames];
int nameCount = 0;
City cityList[kMaxCities];
int cityCount = 0;
char centered[9] = "";
int mapWidth = 0, mapHeight = 0;
uint32_t mapMicros = 0, cityMicros = 0;
uint32_t readMicros = 0, drawMicros = 0, drawSum = 0;
int8_t modes[kLayers] = {-1};

struct View {
  float lat = 0, lon = 0, range = 0;
  uint16_t shown = 0;
  settings::NamedPlace place;
} last;

// What "auto" means: more details the closer one looks.
bool shownAt(Layer l, float range) {
  const bool wide = l >= Shores;
  switch (mode(l)) {
    case Mode::On: return wide || l == Runways || range <= 5;
    case Mode::Off: return false;
    default: break;
  }
  if (wide) return range >= 5;  // the lines are too rough for airports
  switch (l) {
    case Runways: return range <= 100;  // beyond that they are only specks
    case Taxiways:
    case Terminals: return range <= 1.5f;
    case Buildings: return range <= 1;
    default: return range <= 0.5f;
  }
}

void addLine(int x0, int y0, int x1, int y1, Layer color) {
  if (lineCount >= kMaxLines) {
    ++dropped;
    return;
  }
  auto limit = [](int v) { return std::max(-2000, std::min(2000, v)); };
  volatile uint32_t* p = lines + 2 * lineCount++;
  p[0] = uint32_t(uint16_t(limit(x0))) << 16 | uint16_t(limit(y0));
  p[1] = uint32_t(uint16_t(limit(x1))) << 16 | (uint32_t(limit(y1)) & 0xFFF) << 4 | uint32_t(color);
}

void addName(int x, int y, const char* text) {
  for (int i = 0; i < nameCount; ++i) {
    if (!strcmp(nameList[i].text, text) && abs(nameList[i].x - x) + abs(nameList[i].y - y) < 110) return;
  }
  if (nameCount >= kMaxNames) return;
  nameList[nameCount] = {int16_t(x), int16_t(y), ""};
  snprintf(nameList[nameCount++].text, sizeof(Name::text), "%s", text);
}

// The most important airport within 3 NM of the center.
void findCentered(float lat, float lon, char (&centered)[9]) {
  centered[0] = 0;
  uint8_t best = 0;
  airports.inView(lat, lon, 3, 3, 0, [&](uint32_t, const card::Place& p) {
    if (!p.code1[0] || p.rank <= best) return;
    best = p.rank;
    snprintf(centered, sizeof(centered), "%.4s%s%.3s", p.code1, p.code2[0] ? "/" : "", p.code2);
  });
}

void addRunways(float lat, float lon, float w, float h, float scale, int cx, int cy) {
  const float east = 60 * cosf(lat * 0.0174533f);
  // Runways lie around their airport: look a little beyond the edge.
  airports.inView(lat, lon, w + 3, h + 3, 0, [&](uint32_t, const card::Place& p) {
    if (scale < 12 && p.size < 3) return;   // from 10 NM on only large airports
    if (scale < 25 && p.size < 2) return;
    for (int i = 0; i < p.runways; ++i) {
      card::Runway r;
      if (!airports.runway(p, i, r)) return;
      float x[2], y[2];
      for (int e = 0; e < 2; ++e) {
        x[e] = cx + (r.lon5[e] / 1e5f - lon) * east * scale;
        y[e] = cy - (r.lat5[e] / 1e5f - lat) * 60 * scale;
      }
      const float width = (r.widthFt ? r.widthFt : 148) / 6076.0f * scale;
      if (width < 1.5f) {
        addLine(lroundf(x[0]), lroundf(y[0]), lroundf(x[1]), lroundf(y[1]), Runways);
        continue;
      }
      // Outline.
      const float length = std::max(0.1f, hypotf(x[1] - x[0], y[1] - y[0]));
      const float dx = -(y[1] - y[0]) / length * width / 2, dy = (x[1] - x[0]) / length * width / 2;
      const int px[] = {int(lroundf(x[0] + dx)), int(lroundf(x[1] + dx)), int(lroundf(x[1] - dx)), int(lroundf(x[0] - dx))};
      const int py[] = {int(lroundf(y[0] + dy)), int(lroundf(y[1] + dy)), int(lroundf(y[1] - dy)), int(lroundf(y[0] - dy))};
      for (int k = 0; k < 4; ++k) addLine(px[k], py[k], px[(k + 1) % 4], py[(k + 1) % 4], Runways);
    }
  });
}

void addLayout(float lat, float lon, float w, float h, float scale, int cx, int cy, uint8_t wanted,
               bool withNames) {
  // Parts of a line shorter than two pixels are joined.
  float endX = 1e9f, endY = 1e9f;  // of the previous part, in NM
  int keptX = 0, keptY = 0;        // last drawn point
  layout.lines(lat, lon, w, h, wanted, [&](card::LayoutKind kind, const char* name, float x0, float y0, float x1, float y1) {
    const int ax = lroundf(cx + x0 * scale), ay = lroundf(cy - y0 * scale);
    const int bx = lroundf(cx + x1 * scale), by = lroundf(cy - y1 * scale);
    const Layer color = kind == card::LayoutKind::Taxiway    ? Taxiways
                        : kind == card::LayoutKind::Terminal ? Terminals
                        : kind == card::LayoutKind::Gate     ? Gates
                                                             : Buildings;
    if (kind == card::LayoutKind::Gate) {
      addLine(ax, ay, ax, ay, color);
      return;
    }
    if (x0 != endX || y0 != endY) {  // a new line begins
      keptX = ax;
      keptY = ay;
    }
    endX = x1;
    endY = y1;
    if (abs(bx - keptX) + abs(by - keptY) >= 3) {
      addLine(keptX, keptY, bx, by, color);
      if (withNames && kind == card::LayoutKind::Taxiway && name[0] && abs(bx - keptX) + abs(by - keptY) > 24) {
        addName((keptX + bx) / 2, (keptY + by) / 2, name);
      }
      keptX = bx;
      keptY = by;
    }
  });
}

// Shores, rivers and borders. Parts shorter than three pixels are joined.
void addMap(float lat, float lon, float w, float h, float scale, int cx, int cy, uint16_t shown) {
  // Seen from the center, places to the east and west at the same latitude are
  // farther north: like geo::offset(), so that map and aircraft fit together.
  const float bend = tanf(lat * 0.0174533f) / (2 * 3440.065f);
  float endX = 1e9f, endY = 1e9f;
  int keptX = 0, keptY = 0, lastX = 0, lastY = 0;
  Layer lastLayer = kLayers;
  auto finish = [&] {
    if (keptX != lastX || keptY != lastY) addLine(keptX, keptY, lastX, lastY, lastLayer);
  };
  map.lines(lat, lon, w, h + fabsf(bend) * w * w, [&](card::LineKind kind, int, float x0, float y0, float x1, float y1) {
    const Layer layer = kind == card::LineKind::River    ? Rivers
                        : kind == card::LineKind::Border ? Borders
                                                         : Shores;
    if (!(shown & 1 << layer)) return;
    if (x0 != endX || y0 != endY || layer != lastLayer) {  // a new line begins
      finish();
      keptX = lroundf(cx + x0 * scale);
      keptY = lroundf(cy - (y0 + bend * x0 * x0) * scale);
      lastLayer = layer;
    }
    endX = x1;
    endY = y1;
    lastX = lroundf(cx + x1 * scale);
    lastY = lroundf(cy - (y1 + bend * x1 * x1) * scale);
    if (abs(lastX - keptX) + abs(lastY - keptY) < 3) return;
    finish();
    keptX = lastX;
    keptY = lastY;
  });
  finish();
}

// Adds a city unless another one is at nearly the same point.
bool addCity(float eastNm, float northNm, float scale, int cx, int cy, bool chosen) {
  City& c = cityList[cityCount];
  const float x = cx + eastNm * scale, y = cy - northNm * scale;
  if (x < 3 || x >= mapWidth - 3 || y < 3 || y >= mapHeight - 3) return false;
  // Not below the texts in the corners on the left.
  if ((x < 112 && y < 34) || (x < 62 && y > mapHeight - 20)) return false;
  c.x = int16_t(lroundf(x));
  c.y = int16_t(lroundf(y));
  c.chosen = chosen;
  return std::none_of(cityList, cityList + cityCount,
                      [&](const City& o) { return abs(o.x - c.x) < 12 && abs(o.y - c.y) < 12; });
}

// The chosen place and the largest cities. The radar view finds room for the names.
void addCities(float lat, float lon, float w, float h, float scale, int cx, int cy, bool largest,
               const settings::NamedPlace& place) {
  // The code of an airport in the middle is at the top left already.
  if (place.name[0] && strcmp(place.name, centered)) {
    const auto o = geo::offset(lat, lon, place.lat, place.lon);
    if (addCity(o.east, o.north, scale, cx, cy, true)) {
      snprintf(cityList[cityCount++].text, sizeof(City::text), "%s", place.name);
    }
  }
  if (!largest) return;
  card::Place found[kCityChoices];
  const int n = places.largest(lat, lon, w, h, found, kCityChoices);
  for (int i = 0, added = 0; i < n && added < kLargest; ++i) {
    const auto o = geo::offset(lat, lon, found[i].lat(), found[i].lon());
    if (!addCity(o.east, o.north, scale, cx, cy, false)) continue;
    places.names(found[i], cityList[cityCount++].text, sizeof(City::text));
    ++added;
  }
}

}  // namespace

void begin() {
  bool found = sd_card::has(sd_card::Airports) && airports.open(sd_card::file(sd_card::Airports));
  if (sd_card::has(sd_card::Layout)) layout.open(sd_card::file(sd_card::Layout));
#if CYD_DEMO_CARD
  if (!found) {
    static FlashSource airportSource(kDemoAirports, kDemoAirportsEnd);
    static FlashSource layoutSource(kDemoLayout, kDemoLayoutEnd);
    found = airports.open(airportSource) && layout.open(layoutSource);
  }
#endif
  if (sd_card::has(sd_card::Map)) found |= map.open(sd_card::file(sd_card::Map));
  if (sd_card::has(sd_card::Cities)) found |= places.open(sd_card::file(sd_card::Cities));
  last = {};
  if (!found) {
    lineCount = nameCount = cityCount = 0;
    centered[0] = 0;
  } else if (!lines) {
    lines = static_cast<uint32_t*>(heap_caps_malloc(kMaxLines * 8, MALLOC_CAP_32BIT));
  }
  ready = found;
}

bool findAirport(const char* code, float& lat, float& lon) {
  card::Match found[1];
  card::Place p;
  if (!ready || airports.search(code, found, 1) < 1 || found[0].kind != 0) return false;
  if (!airports.get(found[0].id, p)) return false;
  lat = p.lat();
  lon = p.lon();
  return true;
}

void iataOf(const char* icao, char (&iata)[4]) {
  iata[0] = 0;
  card::Match m[1];
  card::Place p;
  if (airports.search(icao, m, 1) < 1 || m[0].kind != 0 || !airports.get(m[0].id, p)) return;
  if (!memcmp(p.code1, icao, 4)) snprintf(iata, sizeof(iata), "%.3s", p.code2);
}

bool canFind() { return airports.ready() || places.ready(); }

int findHits(const char* text, Hit* out, int max) {
  max = std::min(max, kMaxHits);
  card::Match a[kMaxHits], c[kMaxHits];
  const int airportCount = airports.search(text, a, max), cityCount = places.search(text, c, max);
  int n = 0;
  for (int i = 0, k = 0; n < max && (i < airportCount || k < cityCount);) {
    const bool airport = i < airportCount && (k >= cityCount || !c[k].better(a[i]));
    const card::Match& m = airport ? a[i++] : c[k++];
    out[n++] = {m.id, m.kind, airport};
  }
  return n;
}

bool details(const Hit& h, Found& f) {
  card::Place p;
  card::Places& from = h.airport ? airports : places;
  if (!from.get(h.id, p)) return false;
  f = {p.lat(), p.lon(), h.kind, h.airport, "", ""};
  if (h.airport) {
    snprintf(f.title, sizeof(f.title), "%.4s%s%.3s", p.code1, p.code2[0] ? "/" : "", p.code2);
    from.names(p, f.detail, sizeof(f.detail));
    if (!f.title[0]) snprintf(f.title, sizeof(f.title), "%.27s", f.detail);
    return true;
  }
  from.names(p, f.title, sizeof(f.title));
  // Cities of the same name differ in country and size.
  if (p.value >= 1000000) {
    snprintf(f.detail, sizeof(f.detail), "%.2s, %.1f million", p.code2, p.value / 1e6);
  } else {
    snprintf(f.detail, sizeof(f.detail), "%.2s, %d,%03d people", p.code2, int(p.value / 1000), int(p.value % 1000));
  }
  return true;
}

int find(const char* text, Found* out, int max) {
  Hit hits[8];
  const int n = findHits(text, hits, std::min(max, 8));
  for (int i = 0; i < n; ++i) {
    if (!details(hits[i], out[i])) return i;
  }
  return n;
}

bool available() { return lines && ready; }

Mode mode(Layer l) {
  if (modes[0] < 0) {
    const uint32_t stored = settings::mapLayers();
    for (int i = 0; i < kLayers; ++i) modes[i] = std::min(2, int(stored >> (2 * i) & 3));
  }
  return Mode(modes[l]);
}

void setMode(Layer l, Mode m) {
  mode(l);  // loads the others
  modes[l] = int8_t(m);
  uint32_t stored = 0;
  for (int i = 0; i < kLayers; ++i) stored |= uint32_t(modes[i]) << (2 * i);
  settings::setMapLayers(stored);
}

bool update(const settings::Radar& view, int cx, int cy, int width, int height, float scale) {
  if (!available()) return false;
  const float lat = view.lat, lon = view.lon, rangeNm = view.rangeNm;
  uint16_t shown = 0;
  for (int i = 0; i < kLayers; ++i) shown |= shownAt(Layer(i), rangeNm) << i;
  // Follow a moving center in steps of one pixel.
  const float moved = std::max(fabsf(lat - last.lat), fabsf(lon - last.lon) * cosf(lat * 0.0174533f)) * 60 * scale;
  if (last.range == rangeNm && last.shown == shown && moved < 1 && !strcmp(last.place.name, view.place.name) &&
      last.place.lat == view.place.lat && last.place.lon == view.place.lon) {
    return false;
  }
  last = {lat, lon, rangeNm, shown, view.place};
  const uint32_t start = micros();
  mapWidth = width;
  mapHeight = height;
  lineCount = dropped = nameCount = cityCount = 0;
  const float w = std::max(cx, width - cx) / scale, h = height / 2 / scale;
  findCentered(lat, lon, centered);
  if (shown & 1 << Runways) addRunways(lat, lon, w, h, scale, cx, cy);
  uint8_t wanted = 0;
  if (shown & 1 << Taxiways) wanted |= 1 << int(card::LayoutKind::Taxiway);
  if (shown & 1 << Terminals) wanted |= 1 << int(card::LayoutKind::Terminal);
  if (shown & 1 << Buildings) wanted |= 1 << int(card::LayoutKind::Building);
  if (shown & 1 << Gates) wanted |= 1 << int(card::LayoutKind::Gate);
  const int beforeLayout = lineCount;
  if (wanted) addLayout(lat, lon, w, h, scale, cx, cy, wanted, rangeNm <= 0.5f);
  layoutShown = lineCount > beforeLayout;
  const uint32_t startMap = micros();
  // After the airports: if there is not enough room, the airports matter more.
  if (shown & (1 << Shores | 1 << Rivers | 1 << Borders)) addMap(lat, lon, w, h, scale, cx, cy, shown);
  const uint32_t startCities = micros();
  if (mode(Cities) != Mode::Off) {
    addCities(lat, lon, w, h, scale, cx, cy, shown & 1 << Cities, view.place);
  }
  mapMicros = startCities - startMap;
  cityMicros = micros() - startCities;
  readMicros = micros() - start;
  return true;
}

void finishDrawing(lv_layer_t* layer) {
  while (layer->draw_task_head) {
    lv_draw_dispatch_wait_for_request();
    lv_draw_dispatch();
  }
}

// Writes into the picture directly: with LVGL each of the many lines would cost
// memory and time.
void draw(lv_layer_t* layer) {
  if (!available() || !lineCount) return;
  const uint32_t start = micros();
  finishDrawing(layer);  // the background has to be there first
  const lv_area_t& clip = layer->_clip_area;
  const int left = std::max<int>(clip.x1, 0), right = std::min<int>(clip.x2, mapWidth - 1);
  const int top = std::max<int>(clip.y1, 0), bottom = std::min<int>(clip.y2, mapHeight - 1);
  const uint32_t stride = layer->draw_buf->header.stride;
  uint8_t* const data = layer->draw_buf->data;
  const Theme& t = theme::current();
  auto native = [](uint32_t rgb) { return uint16_t(__builtin_bswap16(lv_color_to_u16(lv_color_hex(rgb)))); };
  const uint16_t colors[] = {native(t.runway), native(t.taxiway), native(t.terminal), native(t.building),
                             native(t.gate),   native(t.land),    native(t.river),    native(t.border)};
  const uint16_t water = native(t.water);
  constexpr int kDrawn = sizeof(colors) / sizeof(colors[0]);
  auto plot = [&](int x, int y, uint16_t color) {
    if (x < left || x > right || y < top || y > bottom) return;
    *reinterpret_cast<uint16_t*>(data + (y - layer->buf_area.y1) * stride + (x - layer->buf_area.x1) * 2) = color;
  };
  // Less important first, runways last.
  // Shores twice: first the water, then the land over it.
  for (int turn = kDrawn; turn >= 0; --turn) {
    const bool onlyWater = turn > Shores && turn - 1 == Shores;
    const int pass = turn > Shores ? turn - 1 : turn;
    if (!(last.shown & 1 << pass)) continue;
    int step = 0;  // along the border, for its dashes
    for (int i = 0; i < lineCount; ++i) {
      const volatile uint32_t* p = lines + 2 * i;
      const uint32_t a = p[0], b = p[1];
      if (int(b & 15) != pass) continue;
      int x0 = int16_t(a >> 16), y0 = int16_t(a & 0xFFFF), x1 = int16_t(b >> 16);
      const int y1 = int32_t((b >> 4 & 0xFFF) << 20) >> 20;
      const int dx = abs(x1 - x0), dy = -abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
      int at = step;
      step += std::max(dx, -dy);
      if (std::max(y0, y1) < top - 1 || std::min(y0, y1) > bottom + 1 || std::max(x0, x1) < left - 1 ||
          std::min(x0, x1) > right + 1) {
        continue;
      }
      // Shores have a second line on the side of the water, which is on the left.
      const int waterX = dx >= -dy ? 0 : y1 > y0 ? 1 : -1, waterY = dx < -dy ? 0 : x1 > x0 ? -1 : 1;
      for (int error = dx + dy;; ++at) {
        if (onlyWater) plot(x0 + waterX, y0 + waterY, water);
        else if (pass != Borders || at % 7 < 4) plot(x0, y0, colors[pass]);
        if (x0 == x1 && y0 == y1) break;
        const int twice = 2 * error;
        if (twice >= dy) {
          error += dy;
          x0 += sx;
        }
        if (twice <= dx) {
          error += dx;
          y0 += sy;
        }
      }
    }
  }
  if (clip.y1 <= 0) drawSum = 0;
  drawSum += micros() - start;
  drawMicros = drawSum;
}

const Name* names(int& count) {
  count = nameCount;
  return nameList;
}
const City* cities(int& count) {
  count = cityCount;
  return cityList;
}
const char* centeredAirport() { return centered; }
const char* airportAt(float lat, float lon) {
  static float atLat = 999, atLon = 999;
  static char code[9] = "";
  if (!ready) return "";
  if (atLat != lat || atLon != lon) {
    atLat = lat;
    atLon = lon;
    findCentered(lat, lon, code);
  }
  return code;
}
bool showsLayout() { return available() && lineCount && layoutShown; }
Statistics statistics() { return {lineCount, dropped, readMicros, drawMicros, mapMicros, cityMicros}; }

}  // namespace map_layer
