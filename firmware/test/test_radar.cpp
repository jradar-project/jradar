// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// PC tests for geometry and parser, see firmware/tools/test.sh
#include <cassert>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>

#include "radar/coordinates.hpp"
#include "radar/emergency_news.hpp"
#include "radar/emergency_tracker.hpp"
#include "radar/flight_number.hpp"
#include "radar/mcdu_entry.hpp"
#include "ui/symbols.hpp"
#include "radar/parser.hpp"
#include "radar/route_fit.hpp"

struct StringReader {
  std::string s;
  size_t i = 0;
  int read() { return i < s.size() ? (unsigned char)s[i++] : -1; }
};

static bool near(float a, float b, float tolerance) { return std::fabs(a - b) <= tolerance; }

constexpr size_t kMaxAircraft = 250;

#define CHECK(x) \
  do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); return 1; } } while (0)

int main() {
  // One degree of latitude is 60 NM.
  auto o = geo::offset(50, 8, 51, 8);
  CHECK(near(o.north, 60.04, 0.05) && near(o.east, 0, 0.01));
  o = geo::offset(50, 8, 49, 8);
  CHECK(near(o.north, -60.04, 0.05));
  o = geo::offset(0, 179.5, 0, -179.5);  // across the date line
  CHECK(near(o.east, 60.04, 0.05) && near(o.north, 0, 0.01));
  o = geo::offset(-33.9, 151.2, -33.9, 150.2);
  CHECK(o.east < -49 && o.east > -51);
  // Frankfurt to Munich airport: 162 NM (great circle)
  CHECK(near(geo::offset(50.0333, 8.5706, 48.3538, 11.7861).distance(), 162, 2));
  o = geo::advance({0, 0}, 360, 90, 10);
  CHECK(near(o.east, 1, 0.001) && near(o.north, 0, 0.001));

  // Frankfurt, Hamburg, New York, Singapore.
  const route_fit::Point fra{50.03f, 8.57f}, ham{53.63f, 9.99f}, jfk{40.64f, -73.78f}, sin{1.36f, 103.99f};
  const route_fit::Point home[] = {fra, ham}, far[] = {fra, jfk}, stops[] = {jfk, fra, sin};
  CHECK(route_fit::fits(home, 2, {51.8f, 9.3f}) && route_fit::fits(home, 2, fra));
  CHECK(!route_fit::fits(home, 2, {48.35f, 11.79f}) && !route_fit::fits(home, 2, jfk));
  CHECK(route_fit::fits(far, 2, {58, -30}) && !route_fit::fits(far, 2, {41.9f, 12.5f}));
  CHECK(route_fit::fits(stops, 3, {52, -40}) && route_fit::fits(stops, 3, {25, 60}) && !route_fit::fits(stops, 3, {-33.9f, 151.2f}));

  std::ifstream table("firmware/test/data/coordinates.txt");
  int cases = 0;
  for (std::string line; std::getline(table, line);) {
    if (line.empty() || line[0] == '#') continue;
    std::vector<std::string> f(1);
    for (char c : line) {
      if (c == '|') f.emplace_back();
      else f.back().push_back(c);
    }
    coordinates::Position at;
    const auto result = coordinates::parse(f[0].c_str(), at);
    const char* const names[] = {"ok", "invalid", "longitude", "latdigits", "londigits", "minutes", "range"};
    bool good;
    if (f.size() == 2) {
      good = f[1] == names[int(result)];
    } else {
      char other[40];
      if (at.letters) coordinates::formatDecimal(other, sizeof(other), at.lat, at.lon);
      else coordinates::formatMinutes(other, sizeof(other), at.lat, at.lon);
      good = result == coordinates::Result::Ok && near(at.lat, atof(f[1].c_str()), 2e-5) &&
             near(at.lon, atof(f[2].c_str()), 2e-5) && f[3] == other;
    }
    if (!good) printf("case: %s -> %s\n", line.c_str(), names[int(result)]);
    CHECK(good);
    ++cases;
  }
  CHECK(cases > 30);

  auto guess = [](const char* s) {
    std::string out;
    for (const auto& g : flight_number::guesses(s)) out += (g.registration ? "r:" : "c:") + g.text + " ";
    return out;
  };
  auto starts = [&](const char* s, const char* with) {
    if (guess(s).rfind(with, 0) == 0) return true;
    printf("%s -> %s\n", s, guess(s).c_str());
    return false;
  };
  CHECK(starts("LH123", "c:DLH123 c:CLH123 "));
  CHECK(starts("lh 0123", "c:DLH123 "));
  CHECK(starts("U21234", "c:EZY1234 c:EJU1234 c:EZS1234 "));
  CHECK(starts("BA8A", "c:BAW8A "));
  CHECK(starts("DLH4AB", "c:DLH4AB "));
  CHECK(guess("D-AIUJ") == "r:D-AIUJ ");
  CHECK(guess("daiuj") == "c:DAIUJ r:D-AIUJ r:DAIUJ ");
  CHECK(starts("HBJCA", "c:HBJCA r:HB-JCA "));
  CHECK(starts("N315L", "r:N315L "));
  CHECK(starts("AZ610", "c:ITY610 ") && starts("4Y1321", "c:OCN1321 "));
  for (const char* bad : {"", "A", "a/b", "../x", "12345678901", "M\xC3\xBC", "?x=1"}) CHECK(guess(bad).empty());

  AircraftList list(kMaxAircraft);
  CHECK(list.allocate());
  RadarQuery q;
  q.lat = 50.0333;
  q.lon = 8.5706;

  std::ifstream f("firmware/test/data/adsbfi_eddf_25nm.json");
  std::string sample((std::istreambuf_iterator<char>(f)), {});
  if (sample.empty()) {  // no real answer of the service there: an invented one in the same form
    sample = "{\"ac\":[";
    for (int k = 0; k < 40; ++k) {
      const float lat = 50.0333f + 0.01f * k, lon = 8.5706f - 0.008f * k;
      char s[200];
      snprintf(s, sizeof(s), "%s{\"hex\":\"%06x\",\"flight\":\"TST%d  \",\"alt_baro\":%s,\"gs\":%d,\"track\":%d", k ? "," : "",
               0x3c0000 + k, k, k % 9 ? std::to_string(900 * k).c_str() : "\"ground\"", 10 * k, 9 * k);
      sample += s;
      if (k % 13 != 5) {  // some have no position
        snprintf(s, sizeof(s), ",\"lat\":%.5f,\"lon\":%.5f,\"dst\":%.3f", lat, lon, geo::offset(q.lat, q.lon, lat, lon).distance());
        sample += s;
      }
      sample += "}";
    }
    sample += "],\"msg\":\"No error\"}";
  }

  // Reference values from a normal full parse.
  JsonDocument all;
  CHECK(!deserializeJson(all, sample));
  size_t withPosition = 0;
  for (JsonObjectConst a : all["ac"].as<JsonArrayConst>()) withPosition += a["lat"].is<float>();

  StringReader r{sample};
  CHECK(parser::parse(r, q, list));
  CHECK(list.size() == withPosition && list.size() > 10);
  size_t i = 0;
  for (JsonObjectConst a : all["ac"].as<JsonArrayConst>()) {
    if (!a["lat"].is<float>()) continue;
    CHECK(std::string(list.get(i).hex) == a["hex"].as<std::string>());
    CHECK(near(list.get(i).distanceNm, a["dst"], 0.1));  // distance given by the service
    ++i;
  }

  q.minFl = 100;
  q.maxFl = 200;
  r = {sample};
  CHECK(parser::parse(r, q, list));
  for (size_t n = 0; n < list.size(); ++n) CHECK(list.get(n).altitudeFt >= 10000 && list.get(n).altitudeFt < 20100 && !list.get(n).onGround);
  q.minFl = band::kGround;
  q.maxFl = band::kUnlimited;

  // Every truncated response is reported as incomplete and never crashes.
  const size_t end = sample.rfind(']');
  for (size_t n = 0; n < end; n += 37) {
    r = {sample.substr(0, n)};
    CHECK(!parser::parse(r, q, list));
  }

  r = {"{\"ac\":[],\"msg\":\"No error\"}"};
  CHECK(parser::parse(r, q, list) && list.empty());
  r = {"<html>502 Bad Gateway</html>"};
  CHECK(!parser::parse(r, q, list));
  r = {R"({"ac":[{"hex":"a","flight":"LONGCALLSIGN99","lat":50,"lon":8,"alt_baro":"ground"},{"hex":"b"},{"hex":"c","flight":"AB  ","lat":50,"lon":9,"alt_baro":-25}]})"};
  CHECK(parser::parse(r, q, list) && list.size() == 2);
  CHECK(list.get(0).onGround && std::string(list.get(0).callsign) == "LONGCALL");
  CHECK(std::string(list.get(1).callsign) == "AB" && list.get(1).altitudeFt == -25);

  CHECK(parser::shapeOf("A5", "") == Shape::Heavy && parser::shapeOf("A7", "") == Shape::Helicopter);
  CHECK(parser::shapeOf(nullptr, "C172") == Shape::Light && parser::shapeOf(nullptr, "C17") == Shape::Heavy);
  CHECK(parser::shapeOf("A0", "R44") == Shape::Helicopter && parser::shapeOf(nullptr, "A21N") == Shape::Large);
  CHECK(parser::shapeOf(nullptr, "") == Shape::Unknown && parser::shapeOf("C1", "") == Shape::RescueVehicle);
  CHECK(parser::shapeOf("C2", "GND") == Shape::Vehicle && parser::shapeOf("C2", "EMER") == Shape::RescueVehicle &&
        parser::shapeOf(nullptr, "TWR") == Shape::Tower && parser::shapeOf("C3", "") == Shape::Tower);
  r = {R"({"ac":[{"hex":"a","lat":50,"lon":8,"squawk":"7700","category":"A1"},{"hex":"b","lat":50,"lon":8,"squawk":"7000"}]})"};
  CHECK(parser::parse(r, q, list) && list.get(0).emergency() == Emergency::General &&
        list.get(0).shape() == Shape::Light && list.get(1).emergency() == Emergency::None);

  {  // what is new for the user
    EmergencyNews news;
    Aircraft a, b;
    strcpy(a.hex, "3c1234");
    strcpy(b.hex, "4b5678");
    a.emergencyBits = uint8_t(Emergency::Radio);
    b.emergencyBits = uint8_t(Emergency::General);
    assert(news.isNew(a) && news.isNew(b));
    news.opened(a, 1000);
    assert(!news.isNew(a) && news.isNew(b));
    a.emergencyBits = uint8_t(Emergency::General);  // another code
    assert(news.isNew(a));
    a.emergencyBits = uint8_t(Emergency::Radio);
    for (uint32_t t = 1000; t < 10 * 3600000; t += 600000) {  // active for hours
      news.active(a, t);
      news.forgetOld(t);
      assert(!news.isNew(a));
    }
    news.forgetOld(10 * 3600000 + 20 * 60000);  // no signal for a while
    assert(!news.isNew(a));
    news.forgetOld(12 * 3600000);
    assert(news.isNew(a));
    for (int i = 0; i < 30; ++i) {  // the oldest makes room
      snprintf(b.hex, sizeof(b.hex), "%06x", i);
      news.opened(b, 100000 + i);
      assert(!news.isNew(b));
    }
    strcpy(b.hex, "000000");
    assert(news.isNew(b));
    strcpy(b.hex, "000010");
    assert(!news.isNew(b));
  }
  {
    EmergencyTracker t;
    Aircraft a;
    AircraftList none(1), one(1);
    CHECK(none.allocate() && one.allocate());
    auto with = [&](const Aircraft& x) -> AircraftList& {
      one.clear();
      one.add(x);
      return one;
    };
    strcpy(a.hex, "abc");
    a.emergencyBits = uint8_t(Emergency::General);
    CHECK(t.update(Emergency::General, with(a), 1) && !t.entries()[0].confirmed());
    CHECK(!t.update(Emergency::Radio, none, 2) == false && t.entries().size() == 1);  // other code
    CHECK(!t.update(Emergency::General, with(a), 3) && t.entries()[0].confirmed());
    t.update(Emergency::General, none, 4);
    CHECK(t.entries().size() == 1);  // one miss is forgiven
    t.update(Emergency::General, none, 5);
    CHECK(t.entries().empty());
    t.update(Emergency::General, with(a), 6);
    t.update(Emergency::General, none, 7);
    CHECK(t.entries().empty());  // never confirmed
    a.onGround = true;
    t.update(Emergency::General, with(a), 8);
    CHECK(t.entries().empty());
  }

  // Altitude band with GND as the lowest level.
  using namespace band;
  CHECK(shows(-1, -1, true, true, 0) && !shows(-1, -1, false, true, 500));
  CHECK(shows(-1, 100, true, false, 0) && shows(-1, 100, false, true, 10000) && !shows(-1, 100, false, true, 10100));
  CHECK(!shows(0, 100, true, false, 0) && shows(0, 100, false, true, -50) && shows(0, 500, false, false, 0));
  CHECK(!shows(50, 100, true, true, 6000) && shows(50, 100, false, true, 5000) && !shows(50, 100, false, true, 4900));
  CHECK(shows(-1, 500, true, false, 0) && shows(-1, 500, false, true, 60000) && band::all(-1, 500) && !band::all(0, 500));
  for (int low = -2; low <= 501; ++low) {
    for (int high = -2; high <= 501; ++high) {
      if (!valid(low, high) || (low > 0 && low % 50) || (high > 0 && high % 50)) continue;
      for (int code = 0; code < 4; ++code) {
        int l = low, h = high;
        step(l, h, code & 1, code & 2);
        if (!valid(l, h)) printf("%d-%d code %d -> %d-%d\n", low, high, code, l, h);
        CHECK(valid(l, h));
      }
    }
  }
  // The scale: every movement ends with a valid band, and moving back restores it.
  for (int l : kLower) CHECK(levelAt(position(l), false) == l);
  for (int h : kUpper) CHECK(levelAt(position(h), true) == h);
  for (int low : {-1, 0, 35, 50, 200, 245, 400, 500}) {
    for (int high : {-1, 50, 95, 100, 250, 400, 500}) {
      if (!valid(low, high)) continue;
      for (Part part : {Part::Lower, Part::Upper, Part::Both}) {
        for (float moved = -12; moved <= 12; moved += 0.25f) {
          int l = low, h = high;
          drag(part, moved, l, h);
          CHECK(valid(l, h));
          if (moved == 0) CHECK(l == low && h == high);
        }
      }
    }
  }
  {
    int l = 50, h = 250;
    drag(Part::Both, 2.2f, l, h);
    CHECK(l == 150 && h == 350);
    l = 200, h = 245;
    drag(Part::Both, 1, l, h);
    CHECK(l == 250 && h == 295);
    l = 50, h = 250;
    drag(Part::Upper, -4.9f, l, h);  // pushes the other one down
    CHECK(l == 0 && h == 50);
    l = -1, h = 500;
    drag(Part::Both, 3, l, h);
    CHECK(l == -1 && h == 500);
    // Only above FL400, the counterpart of GND to GND.
    l = 100, h = 200;
    drag(Part::Lower, 20, l, h);
    CHECK(l == 500 && h == 500 && !shows(l, h, false, true, 40000) && shows(l, h, false, true, 41000) && !shows(l, h, true, true, 0) &&
          !shows(l, h, false, false, 0) && grabbed(l, h, 9, 18) == Part::Lower);
    // As the finger does it without lifting: down pushes the lower one, up leaves it there.
    l = 200, h = 500;
    drag(Part::Upper, -7, l, h);
    CHECK(l == 50 && h == 100);
    h = 500;  // the beginning of this movement
    drag(Part::Upper, -2, l, h);
    CHECK(l == 50 && h == 350);
    CHECK(grabbed(50, 250, 5.8f, 18) == Part::Upper && grabbed(50, 250, 2.3f, 18) == Part::Lower && grabbed(50, 250, 4, 18) == Part::Both);
    CHECK(grabbed(50, 100, 2.5f, 18) == Part::Both && grabbed(-1, -1, 4, 18) == Part::Upper && grabbed(100, 200, 0, 18) == Part::Lower);
  }
  for (int current : kLower) {
    for (int k = 0; k < choices(false); ++k) {
      int l = current, h = 500;
      const int up = kUpper[std::min(k, choices(true) - 1)];
      choose(l, h, true, up);
      CHECK(valid(l, h) && h == up);
      choose(l, h, false, kLower[k]);
      CHECK(valid(l, h) && l == kLower[k]);
    }
  }
  CHECK(valid(-1, -1) && !valid(0, 0) && !valid(0, -1) && !valid(100, 50) && !valid(-2, 100) && !valid(0, 550));
  auto after = [](int l, int h, bool upper, int up, int level = 0) {
    up < 0 ? choose(l, h, upper, level) : step(l, h, upper, up);
    return std::to_string(l) + " " + std::to_string(h);
  };
  CHECK(after(100, 150, false, 1) == "150 200" && after(100, 150, true, 0) == "50 100");  // pushes
  CHECK(after(350, 400, false, 1) == "400 500" && after(400, 500, false, 1) == "500 500" && after(500, 500, false, 1) == "500 500" && after(500, 500, false, 0) == "400 500");
  CHECK(after(400, 500, true, 0) == "350 400" && after(0, 50, true, 0) == "-1 -1");
  CHECK(after(-1, -1, true, 1) == "-1 50" && after(-1, -1, false, 1) == "0 50" && after(-1, 100, false, 0) == "-1 100");
  CHECK(after(0, 100, false, -1, 300) == "300 350" && after(300, 500, true, -1, 100) == "50 100");
  CHECK(after(300, 500, true, -1, 50) == "0 50" && after(50, 100, true, -1, -1) == "-1 -1");
  CHECK(after(50, 100, false, -1, 400) == "400 500" && after(100, 300, true, -1, 200) == "100 200");
  int low = 0, high = 50;
  step(low, high, true, false);
  CHECK(low == -1 && high == -1);
  step(low, high, false, true);
  CHECK(low == 0 && high == 50);

  {  // Symbols: the stored eighth of the circle gives all directions.
    using namespace symbols;
    CHECK(stepOf(0) == 0 && stepOf(90) == 16 && stepOf(359) == 0 && stepOf(354) == 63);
    for (int p = 0; p < kPictures; ++p) {
      const auto pic = Picture(p);
      const int h = half(pic);
      for (int s = 0; s < kSteps; ++s) {
        int jump = 0, sum = 0;
        for (int v = -h; v <= h; ++v) {
          for (int u = -h; u <= h; ++u) {
            const int c = cover(pic, s, u, v);
            CHECK(c == cover(pic, (s + 16) % 64, -v, u));   // turned by 90 degrees
            CHECK(abs(c - cover(pic, (64 - s) % 64, -u, v)) <= 1);  // mirrored left to right
            jump += abs(c - cover(pic, (s + 1) % 64, u, v));
            sum += c;
          }
        }
        CHECK(sum > 0 && jump < sum);  // no jump between neighboring directions
      }
    }
    for (int s = 0; s < kSteps; ++s) {  // the nose points to where it flies
      const double a = s * 2 * 3.14159265 / kSteps;
      const int u = int(std::lround(6 * std::sin(a))), v = int(std::lround(-6 * std::cos(a)));
      CHECK(cover(PlaneLarge, s, u, v) >= 5 && cover(ArrowLarge, s, -u, -v) < 5);
    }
  }

  {  // Scratchpad entries.
    using namespace mcdu_entry;
    int v = 0;
    CHECK(level("240", true, v) == Result::Ok && v == 240);
    CHECK(level("FL050", false, v) == Result::Ok && v == 50);
    CHECK(level("5000", false, v) == Result::Format && level("24000", true, v) == Result::Format);  // no feet
    CHECK(level("GND", true, v) == Result::Ok && v == band::kGround);
    CHECK(level("0", false, v) == Result::Ok && v == 0 && level("0", true, v) == Result::Range);
    CHECK(level("410", true, v) == Result::Ok && v == band::kUnlimited);
    CHECK(level("410", false, v) == Result::Ok && v == band::kUnlimited && level("601", true, v) == Result::Range);
    for (const char* s : {"", "FL", "FL2400", "24A", "-5", "123456", "FLGND", "2.5"}) {
      CHECK(level(s, true, v) == Result::Format);
    }
    double d = 0;
    CHECK(number("0.5", 0.5, 100, d) == Result::Ok && d == 0.5 && number(".5", 0.5, 100, d) == Result::Ok);
    CHECK(number("30NM", 0.5, 100, d) == Result::Ok && d == 30 && number("300", 0.5, 100, d) == Result::Range);
    CHECK(number("0.1", 0.5, 100, d) == Result::Range);
    for (const char* s : {"", "5O", "NM", "-5", "FL300", "1E1", "5.5.5"}) {
      CHECK(number(s, 0.5, 100, d) == Result::Format);
    }
    char c[8];
    compact(" FL 300 ", c, sizeof(c));
    CHECK(!strcmp(c, "FL300"));
    compact("1 2 3 4 5 6 7 8 9", c, sizeof(c));
    CHECK(!strcmp(c, "1234567"));
    // From a level between those of the table to the next one of the table.
    int low = 0, high = 240;
    band::step(low, high, true, true);
    CHECK(high == 250);
    high = 240;
    band::step(low, high, true, false);
    CHECK(high == 200);
    low = 120;
    band::step(low, high, false, true);
    CHECK(low == 150);
    low = 120;
    band::step(low, high, false, false);
    CHECK(low == 100);
  }

  // Callsign not entered by the crew.
  r = {R"({"ac":[{"hex":"a","flight":"@@@@@@@@","r":"D-AMAG","lat":50,"lon":8},{"hex":"b","flight":"DLH4@@@@","lat":50,"lon":8},{"hex":"c","flight":"EWG21X  ","lat":50,"lon":8}]})"};
  CHECK(parser::parse(r, q, list) && list.size() == 3 && !list.get(0).callsign[0] &&
        !strcmp(list.get(0).registration, "D-AMAG") && !strcmp(list.get(1).callsign, "DLH4") &&
        !strcmp(list.get(2).callsign, "EWG21X"));

  // Says it is flying, but is too slow for it.
  r = {R"({"ac":[{"hex":"a","lat":50,"lon":8,"alt_baro":300,"gs":0,"category":"A3"},{"hex":"b","lat":50,"lon":8,"alt_baro":300,"gs":35,"category":"A1"},{"hex":"c","lat":50,"lon":8,"alt_baro":300,"gs":5,"category":"A7"},{"hex":"d","lat":50,"lon":8,"alt_baro":300,"category":"A3"}]})"};
  CHECK(parser::parse(r, q, list) && list.size() == 4 && list.get(0).onGround && !list.get(1).onGround &&
        !list.get(2).onGround && !list.get(3).onGround);

  r = {R"({"ac":[{"hex":"a","lat":50,"lon":8,"true_heading":91.6},{"hex":"b","lat":50,"lon":8,"true_heading":10,"track":20},{"hex":"c","lat":50,"lon":8}]})"};
  CHECK(parser::parse(r, q, list) && list.get(0).hasTrack && list.get(0).track == 92 && list.get(1).track == 20 &&
        !list.get(2).hasTrack);

  // More aircraft than fit: the nearest ones are kept.
  std::string many = "{\"ac\":[";
  for (int k = 400; k > 0; --k) {
    many += "{\"hex\":\"" + std::to_string(k) + "\",\"lat\":" + std::to_string(50.0333 + k * 0.01) +
            ",\"lon\":8.5706}" + (k > 1 ? "," : "");
  }
  r = {many + "]}"};
  CHECK(parser::parse(r, q, list) && list.size() == kMaxAircraft);
  for (size_t n = 0; n < list.size(); ++n) CHECK(atoi(list.get(n).hex) <= int(kMaxAircraft));

  printf("all tests passed\n");
}
