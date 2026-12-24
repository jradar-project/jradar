// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// Reads {"ac":[{...},{...}], ...} one aircraft at a time, so that memory use
// does not depend on the size of the response.
#pragma once

#include <ArduinoJson.h>

#include <cmath>
#include <cstring>

#include "radar/aircraft.hpp"
#include "radar/aircraft_list.hpp"
#include "radar/geo.hpp"

namespace parser {

// Adds one character of push-back to a reader with int read().
template <class Reader>
class Pushback {
 public:
  explicit Pushback(Reader& r) : r_(r) {}
  int read() {
    if (saved_ >= 0) {
      const int c = saved_;
      saved_ = -1;
      return c;
    }
    return r_.read();
  }
  size_t readBytes(char* out, size_t n) {
    size_t i = 0;
    for (; i < n; ++i) {
      const int c = read();
      if (c < 0) break;
      out[i] = char(c);
    }
    return i;
  }
  void unread(int c) { saved_ = c; }

 private:
  Reader& r_;
  int saved_ = -1;
};

template <size_t N>
void copyTrimmed(char (&out)[N], const char* in) {
  size_t n = in ? strnlen(in, N - 1) : 0;
  while (n > 0 && in[n - 1] == ' ') --n;
  if (n) memcpy(out, in, n);
  out[n] = 0;
}

// Size class sent by the aircraft; for those without one a few common types.
inline Shape shapeOf(const char* category, const char* type) {
  if (category && category[0] == 'A') {
    switch (category[1]) {
      case '1': return Shape::Light;
      case '2': return Shape::Small;
      case '3':
      case '4': return Shape::Large;
      case '5': return Shape::Heavy;
      case '6': return Shape::Fast;
      case '7': return Shape::Helicopter;
    }
  } else if (category && category[0] == 'B') {
    switch (category[1]) {
      case '1': return Shape::Glider;
      case '2': return Shape::Balloon;
      case '4': return Shape::Light;
      case '6': return Shape::Drone;
    }
  }
  // Vehicles on the airport: type codes of the service first, they are more exact.
  if (type && !strcmp(type, "EMER")) return Shape::RescueVehicle;
  if (type && !strcmp(type, "TWR")) return Shape::Tower;
  if (type && !strcmp(type, "GND")) return Shape::Vehicle;
  if (category && category[0] == 'C') {
    return category[1] == '1' ? Shape::RescueVehicle : category[1] == '2' ? Shape::Vehicle : Shape::Tower;
  }
  struct Entry {
    const char* prefix;
    Shape shape;
  };
  static constexpr Entry kTypes[] = {
      {"C15", Shape::Light}, {"C17", Shape::Light}, {"C18", Shape::Light},
      {"C20", Shape::Light}, {"DR4", Shape::Light}, {"DV20", Shape::Light},
      {"DA4", Shape::Light}, {"SR2", Shape::Light}, {"P28", Shape::Light},
      {"PA", Shape::Light},  {"R22", Shape::Helicopter}, {"R44", Shape::Helicopter},
      {"R66", Shape::Helicopter}, {"EC", Shape::Helicopter}, {"H1", Shape::Helicopter},
      {"AS3", Shape::Helicopter}, {"A33", Shape::Heavy}, {"A34", Shape::Heavy},
      {"A35", Shape::Heavy}, {"A38", Shape::Heavy}, {"B74", Shape::Heavy},
      {"B77", Shape::Heavy}, {"B78", Shape::Heavy}, {"A2", Shape::Large},
      {"A3", Shape::Large}, {"B73", Shape::Large}, {"B3", Shape::Large}};
  // "C17" would match the C-17 transport, too.
  if (type && strcmp(type, "C17") == 0) return Shape::Heavy;
  for (const auto& e : kTypes) {
    if (type && strncmp(type, e.prefix, strlen(e.prefix)) == 0) return e.shape;
  }
  return Shape::Unknown;
}

// Some aircraft always say that they are flying. If they are slower than they can
// fly, they stand or taxi. Small ones may be slow over the ground in strong wind.
// Helicopters, balloons, gliders and drones can really be that slow.
inline bool tooSlowToFly(Shape shape, float knots) {
  switch (shape) {
    case Shape::Small:
    case Shape::Large:
    case Shape::Heavy:
    case Shape::Fast: return knots < 50;
    case Shape::Light: return knots < 30;
    default: return false;
  }
}

#if CYD_DEBUG
inline std::vector<std::string> testSquawks;  // addresses of aircraft with an invented emergency
#endif

inline Emergency emergencyOf(const char* squawk) {
  if (!squawk) return Emergency::None;
  if (!strcmp(squawk, "7500")) return Emergency::Hijack;
  if (!strcmp(squawk, "7600")) return Emergency::Radio;
  if (!strcmp(squawk, "7700")) return Emergency::General;
  return Emergency::None;
}

// Callsigns consist of letters and digits. If the crew did not enter one, some
// transponders send "@@@@@@@@": the code for "no character".
inline void cleanCallsign(char* s) {
  char* out = s;
  for (; *s; ++s) {
    if ((*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9')) *out++ = *s;
  }
  *out = 0;
}

inline bool convert(JsonObjectConst o, Aircraft& a) {
  if (!o["lat"].is<float>() || !o["lon"].is<float>()) return false;
  a.lat = o["lat"];
  a.lon = o["lon"];
  copyTrimmed(a.hex, o["hex"]);
  copyTrimmed(a.callsign, o["flight"]);
  cleanCallsign(a.callsign);
  copyTrimmed(a.registration, o["r"]);
  copyTrimmed(a.type, o["t"]);
  JsonVariantConst alt = o["alt_baro"];
  if (alt.is<const char*>()) {
    a.onGround = strcmp(alt.as<const char*>(), "ground") == 0;
  } else if (alt.is<float>()) {
    a.altitudeFt = int32_t(alt.as<float>());
    a.hasAltitude = true;
  }
  a.speedKt = int16_t(o["gs"] | 0.0f);
  // On the ground most aircraft send where the nose points instead of a track.
  JsonVariantConst direction = o["track"].is<float>() ? o["track"] : o["true_heading"];
  a.hasTrack = direction.is<float>();
  a.track = int16_t(lroundf(direction | 0.0f));
  a.verticalRate = int16_t(o["baro_rate"] | 0.0f);
  a.positionAge = uint16_t(fminf(o["seen_pos"] | 0.0f, 1600) * 10);
  a.shapeBits = uint8_t(shapeOf(o["category"], a.type));
  if (!isAircraft(a.shape())) {
    a.onGround = true;
    a.registration[0] = 0;  // only says "GND" or "TWR"
  }
  if (o["gs"].is<float>() && tooSlowToFly(a.shape(), o["gs"])) a.onGround = true;
  a.emergencyBits = uint8_t(emergencyOf(o["squawk"]));
#if CYD_DEBUG
  for (const auto& hex : testSquawks) {
    if (hex == a.hex) a.emergencyBits = uint8_t(Emergency::General);
  }
#endif
  return true;
}

// The nearest ones stay if there are too many.
inline void add(AircraftList& list, const Aircraft& a) {
  if (list.add(a) || list.empty()) return;
  size_t far = 0;
  float distance = -1;
  for (size_t i = 0; i < list.size(); ++i) {
    const float d = list.get(i).distanceNm;
    if (d > distance) {
      distance = d;
      far = i;
    }
  }
  if (a.distanceNm < distance) list.set(far, a);
}

// Returns true only if the list was read to its end.
template <class Reader>
bool parse(Reader& reader, const RadarQuery& query, AircraftList& out) {
  out.clear();
  Pushback<Reader> in(reader);
  const char* const start = "\"ac\"";
  int c;
  for (size_t matched = 0; matched < 4;) {
    if ((c = in.read()) < 0) return false;
    matched = c == start[matched] ? matched + 1 : (c == '"' ? 1 : 0);
  }
  do {
    if ((c = in.read()) < 0) return false;
  } while (c != '[');

  JsonDocument filter;
  for (const char* key : {"hex", "flight", "r", "t", "lat", "lon", "alt_baro", "gs",
                          "track", "baro_rate", "seen_pos", "category", "squawk", "true_heading"}) {
    filter[key] = true;
  }
  JsonDocument doc;
  for (;;) {
    c = in.read();
    if (c < 0) return false;
    if (c == ']') return true;
    if (c != '{') continue;  // comma or white space
    in.unread(c);
    if (deserializeJson(doc, in, DeserializationOption::Filter(filter))) return false;
    Aircraft a;
    if (!convert(doc.as<JsonObjectConst>(), a) || !query.accepts(a)) continue;
    a.distanceNm = geo::offset(query.lat, query.lon, a.lat, a.lon).distance();
    add(out, a);
  }
}

}  // namespace parser
