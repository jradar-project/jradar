// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// PC tests for the card tables with the real files in firmware/card_files.
#include <cstdio>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "card/layout.hpp"
#include "card/map.hpp"
#include "card/places.hpp"
#include "card/tables.hpp"

#define CHECK(x) \
  do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); return 1; } } while (0)

struct File : card::Source {
  std::vector<char> data;
  uint32_t reads = 0;
  explicit File(const char* name) {
    std::ifstream f(std::string("firmware/card_files/") + name, std::ios::binary);
    data.assign(std::istreambuf_iterator<char>(f), {});
  }
  bool read(uint32_t offset, void* out, size_t size) override {
    ++reads;
    if (offset >= data.size()) return false;
    memset(out, 0, size);  // the last sector is not full
    memcpy(out, &data[offset], std::min(size, data.size() - offset));
    return true;
  }
  uint32_t taken() { const uint32_t n = reads; reads = 0; return n; }
};

static std::string nameOf(card::Places& p, uint32_t id) {
  card::Place x;
  char name[64] = "";
  if (p.get(id, x)) p.names(x, name, sizeof(name));
  return name;
}
static std::string first(card::Places& p, const char* text, int n = 1) {
  card::Match m[6];
  std::string out;
  const int found = p.search(text, m, 6);
  for (int i = 0; i < found && i < n; ++i) out += (i ? "|" : "") + nameOf(p, m[i].id);
  return out;
}

int main() {
  File af("airports.bin"), cf("cities.bin"), xf("aircraft.bin"), rf("routes.bin"), lf("airlines.bin");
  if (af.data.empty()) {
    printf("card tests skipped: no files, run firmware/tools/card/tables.py\n");
    return 0;
  }
  card::Places airports, cities;
  CHECK(airports.open(af) && cities.open(cf));
  CHECK(!airports.open(xf) && !airports.ready() && airports.open(af));  // wrong file

  // Codes and names.
  for (const char* q : {"EDDF", "eddf", "FRA"}) CHECK(first(airports, q) == "Frankfurt Main Airport");
  CHECK(first(airports, "JFK").find("Kennedy") != std::string::npos);
  CHECK(first(airports, "Muenchen").find("Munich") != std::string::npos || first(airports, "Munich").find("Munich") != std::string::npos);
  CHECK(first(cities, "Muenchen") == "Muenchen" || first(cities, "Muenchen") == "Munich");
  CHECK(first(cities, "Munchen") == first(cities, "Muenchen"));
  CHECK(first(cities, "Koeln") == first(cities, "Cologne"));
  CHECK(first(cities, "Frankfurt am") == "Frankfurt am Main");  // longer than the key
  CHECK(first(cities, "Neustadt an der Wein").find("Neustadt") == 0);
  CHECK(first(cities, "New Y").find("New York") == 0);
  if (first(cities, "York") != "York") printf("York: %s\n", first(cities, "York", 5).c_str());
  CHECK(first(cities, "York") == "York" && first(cities, "Qqqqq").empty() && first(cities, "").empty());
  cf.taken();
  for (const char* q : {"S", "SA", "FRANK", "BERLIN"}) {
    const std::string r = first(cities, q, 3);
    printf("  %-7s %4u sectors: %s\n", q, cf.taken(), r.c_str());
  }
  printf("  airports F: %s\n", first(airports, "FRANK", 4).c_str());

  CHECK(first(airports, "FRANKF") == "Frankfurt Main Airport" && first(cities, "FRANK") == "Frankfurt am Main");
  printf("  LONDON: %s\n", first(airports, "LONDON", 6).c_str());
  CHECK(first(airports, "LONDON", 6).find("Heathrow") != std::string::npos);
  CHECK(first(airports, "PARIS", 3).find("Charles de Gaulle") != std::string::npos);
  for (const char* q : {"BER", "MUC", "HAM", "PARIS", "Heath"}) printf("  %-6s %s\n", q, first(airports, q, 3).c_str());

  // Contained somewhere, in steps.
  card::Match m[5];
  int found = 0;
  uint32_t next = 0, steps = 0;
  while (cities.searchInside("ankfur", next, 500, m, found, 5)) ++steps;
  CHECK(found >= 1 && nameOf(cities, m[0].id) == "Frankfurt am Main" && m[0].kind == 4);
  printf("  search inside: %u sectors in %u steps\n", cf.taken(), steps + 1);

  // Rectangle: compare with a check of every record, also across the date line
  // and near the poles.
  struct { float lat, lon, w, h; } views[] = {{50.03f, 8.57f, 140, 105}, {-17.8f, 179.9f, 140, 105}, {52, -179.9f, 250, 200},
                                              {78.2f, 15.5f, 140, 105}, {89, 0, 100, 80}, {0, 0, 140, 105}, {-54.8f, -68.3f, 30, 25}};
  for (auto& v : views) {
    for (auto* file : {&airports, &cities}) {
      std::set<uint32_t> fast, slow;
      cf.taken(), af.taken();
      CHECK(file->inView(v.lat, v.lon, v.w, v.h, 0, [&](uint32_t id, const card::Place&) { fast.insert(id); }));
      const uint32_t reads = cf.taken() + af.taken();
      for (uint32_t id = 0; id < file->count(); ++id) {
        card::Place p;
        CHECK(file->get(id, p));
        float x = std::fabs(p.lon() - v.lon);
        if (x > 180) x = 360 - x;
        if (std::fabs(p.lat() - v.lat) * 60 <= v.h && x * 60 * std::cos(p.lat() * 0.0174533f) <= v.w) slow.insert(id);
      }
      CHECK(fast == slow);
      if (&v == views) printf("  100 NM around Frankfurt: %zu places, %u sectors\n", fast.size(), reads);
    }
  }
  // The fast search for the largest finds the same as looking at every city.
  for (auto c : {std::pair<float, float>{50.03f, 8.57f}, {51.5f, -0.1f}, {-17.8f, 179.9f}, {40.7f, -74.0f}, {69.6f, 18.9f}}) {
    for (float range : {5.0f, 25.0f, 100.0f, 250.0f}) {
      std::multimap<std::pair<int, int>, uint32_t, std::greater<>> all;
      cities.inView(c.first, c.second, range * 1.2f, range * 1.05f, 0, [&](uint32_t, const card::Place& p) { all.insert({{p.rank, p.value}, p.text}); });
      card::Place best[10];
      cf.taken();
      const int n = cities.largest(c.first, c.second, range * 1.2f, range * 1.05f, best, 10);
      CHECK(n == int(std::min<size_t>(10, all.size())));
      if (c.first > 50 && c.first < 51) printf("  largest cities, %.0f NM: %u sectors\n", range, cf.taken());
      auto it = all.begin();
      for (int i = 0; i < n; ++i, ++it) CHECK(it->first.first == best[i].rank && it->first.second == best[i].value);
    }
  }

  // The four largest cities near Frankfurt.
  std::multimap<int, std::string> big;
  cities.inView(50.03f, 8.57f, 28, 21, 0, [&](uint32_t id, const card::Place& p) { big.emplace(-p.value, nameOf(cities, id)); });
  std::string four;
  int n = 0;
  for (auto& b : big) if (n++ < 4) four += b.second + " ";
  printf("  largest within 20 NM: %s\n", four.c_str());
  CHECK(four.find("Frankfurt am Main Wiesbaden Mainz") == 0);

  // Runways of Frankfurt: 4, about 4000 m apart ends.
  card::Match hit[1];
  CHECK(airports.search("EDDF", hit, 1) == 1 && hit[0].kind == 0);
  card::Place eddf;
  CHECK(airports.get(hit[0].id, eddf) && eddf.runways == 4 && !memcmp(eddf.code2, "FRA", 3));
  for (int i = 0; i < 4; ++i) {
    card::Runway r;
    CHECK(airports.runway(eddf, i, r) && !r.estimated && r.widthFt > 140 && r.widthFt < 210);
    const float dy = (r.lat5[1] - r.lat5[0]) / 1e5f * 60, dx = (r.lon5[1] - r.lon5[0]) / 1e5f * 60 * std::cos(0.873f);
    CHECK(std::fabs(std::hypot(dx, dy) * 6076 - r.lengthFt) < 400);
    printf("  EDDF %s/%s %u ft\n", r.name[0], r.name[1], r.lengthFt);
  }
  card::Runway none;
  CHECK(!airports.runway(eddf, 4, none));

  card::AircraftTable aircraft;
  card::AircraftTable::Entry e;
  if (!xf.data.empty()) {  // not part of the releases
    CHECK(aircraft.open(xf) && aircraft.find(0x3C6444, e));
    CHECK(std::string(e.type) == "A319" && e.year == 2010 && std::string(e.serial) == "4455");
    xf.taken();
    CHECK(!aircraft.find(0x000001, e) && !aircraft.find(0xFFFFFF, e));
    printf("  A319 is %s, search: %u sectors\n", "found", xf.taken() / 2);
  }

  card::RouteTable routes;
  uint16_t stops[4];
  card::RouteTable::Stop s;
  CHECK(routes.open(rf) && routes.find("DLH100", stops) == 2);
  CHECK(routes.stop(stops[0], s) && std::string(s.icao) == "EDDF" && routes.stop(stops[1], s) && std::string(s.icao) == "EDDM");
  CHECK(routes.find("DLH0100", stops) == 2 && routes.find("XXX999", stops) == 0 && routes.find("", stops) == 0 &&
        routes.find("DLH100000000", stops) == 0);

  card::AirlineTable airlines;
  char name[48], radio[32];
  if (!lf.data.empty()) {  // not part of the releases
    CHECK(airlines.open(lf) && airlines.find("DLH447", name, sizeof(name), radio, sizeof(radio)));
    CHECK(std::string(name) == "Lufthansa" && std::string(radio) == "LUFTHANSA");
    CHECK(airlines.find("EZY", name, sizeof(name), radio, sizeof(radio)) && std::string(radio) == "EASY");
    CHECK(!airlines.find("D", name, sizeof(name), radio, sizeof(radio)) && !airlines.find("QQQ", name, sizeof(name), radio, sizeof(radio)));
  }

  // The water must be on the left of the nearest coast or shore.
  File mf("map.bin");
  card::Map map;
  CHECK(map.open(mf));
  struct { float lat, lon; bool water; const char* name; } spots[] = {
      {55.64f, 12.72f, true, "Oresund"}, {55.70f, 12.45f, false, "Copenhagen"}, {47.62f, 9.38f, true, "Lake Constance"},
      {47.75f, 9.40f, false, "north of it"}, {54.0f, 8.0f, true, "German Bight"}, {53.0f, 9.0f, false, "Bremen"},
      {41.9f, 51.0f, true, "Caspian Sea"}, {-17.0f, 179.95f, true, "Fiji, date line"}, {51.0f, 1.45f, true, "Dover Strait"}};
  int clear = 0;
  for (auto& s : spots) {
    for (float range : {10.0f, 40.0f, 100.0f}) {
      float best = 1e9f;
      bool left = false, corner = false;
      CHECK(map.lines(s.lat, s.lon, range * 1.4f, range * 1.05f, [&](card::LineKind k, int, float x0, float y0, float x1, float y1) {
        if (k != card::LineKind::Coast && k != card::LineKind::Lake) return;
        const float dx = x1 - x0, dy = y1 - y0, l = dx * dx + dy * dy;
        const float t = l > 0 ? std::max(0.0f, std::min(1.0f, -(x0 * dx + y0 * dy) / l)) : 0;
        const float d = std::hypot(x0 + t * dx, y0 + t * dy);
        if (d < best) {
          best = d;
          corner = t <= 0 || t >= 1;  // two lines are equally near: not clear
          left = dx * -y0 - dy * -x0 > 0;
        }
      }));
      const bool right = best > 1e8f || corner || left == s.water;
      if (!right) printf("%s at %.0f NM: wrong side\n", s.name, range);
      CHECK(right);
      clear += best < 1e8f && !corner;
    }
  }

  printf("  water side: %d clear cases, all right\n", clear);
  CHECK(clear >= 12);

  // Airport layouts. The taxiways have to be near the runways of the same airport,
  // which come from another source.
  File gf("layout.bin");
  if (!gf.data.empty()) {
    card::Layout layout;
    CHECK(layout.open(gf));
    for (const char* icao : {"EDDF", "EGLL", "EDDM", "EDDC", "LFPG", "KORD", "SBGR", "FAOR", "YSSY", "NZAA", "WSSS", "UUEE"}) {
      card::Match found[1];
      card::Place p;
      CHECK(airports.search(icao, found, 1) == 1 && airports.get(found[0].id, p));
      int counts[5] = {}, inView = 0;
      float nearest = 1e9f;
      card::Runway r;
      CHECK(airports.runway(p, 0, r));
      const float ex = (r.lon5[0] / 1e5f - p.lon()) * 60 * std::cos(p.lat() * 0.0174533f);
      const float ey = (r.lat5[0] / 1e5f - p.lat()) * 60;
      CHECK(layout.lines(p.lat(), p.lon(), 4, 4, 31, [&](card::LayoutKind k, const char*, float x0, float y0, float, float) {
        ++counts[int(k)];
        if (k == card::LayoutKind::Taxiway) nearest = std::min(nearest, std::hypot(x0 - ex, y0 - ey));
      }));
      gf.taken();
      CHECK(layout.lines(p.lat(), p.lon(), 1.2f, 1.05f, 7, [&](card::LayoutKind, const char*, float, float, float, float) { ++inView; }));
      printf("  %s: %d taxiway, %d terminal, %d building segments; view of 1 NM: %d in %u sectors; taxiway %.0f m from a runway end\n",
             icao, counts[0], counts[1], counts[2], inView, gf.taken(), nearest * 1852);
      CHECK(counts[0] > 100 && counts[1] > 10 && nearest < 0.2f);
    }
    int sea = 0;
    CHECK(layout.lines(54.5f, 6.0f, 2, 2, 31, [&](card::LayoutKind, const char*, float, float, float, float) { ++sea; }) && sea == 0);
    for (size_t size : {0u, 70u, 2000u, 200000u}) {
      File cut("layout.bin");
      cut.data.resize(size);
      card::Layout x;
      if (x.open(cut)) x.lines(50.03f, 8.56f, 2, 2, 31, [](card::LayoutKind, const char*, float, float, float, float) {});
    }
  }

  // Damaged or cut files must not crash.
  for (size_t size : {0u, 10u, 64u, 5000u, 300000u, 3000000u}) {
    File half("map.bin");
    half.data.resize(size);
    card::Map x;
    if (x.open(half)) x.lines(55, 12, 100, 100, [](card::LineKind, int, float, float, float, float) {});
    File cut("airports.bin");
    cut.data.resize(size);
    card::Places p;
    if (p.open(cut)) {
      card::Match x[3];
      p.search("EDDF", x, 3);
      p.inView(50, 8, 100, 100, 0, [](uint32_t, const card::Place&) {});
    }
  }
  printf("card tests passed\n");
}
