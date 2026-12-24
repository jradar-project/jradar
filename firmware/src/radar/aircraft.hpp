// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// Data types shared by the client and the radar view. No Arduino code here,
// so that the logic can be tested on the PC.
#pragma once

#include <cstdint>
#include <cstring>

#include "radar/altitude_band.hpp"

// Decides which symbol is drawn.
enum class Shape : uint8_t {
  Unknown, Light, Small, Large, Heavy, Fast, Helicopter, Glider, Balloon, Drone,
  Vehicle, RescueVehicle, Tower  // on the airport, no aircraft
};
inline bool isAircraft(Shape s) { return s < Shape::Vehicle; }

enum class Emergency : uint8_t { None, Hijack, Radio, General };
inline const char* squawkOf(Emergency e) {
  return e == Emergency::Hijack ? "7500" : e == Emergency::Radio ? "7600" : e == Emergency::General ? "7700" : "";
}

// Hundreds of these are kept in memory: 56 bytes, mind the order.
struct Aircraft {
  char hex[8] = "";  // address, 6 digits, may start with "~"
  char callsign[9] = "";
  char registration[9] = "";
  char type[5] = "";
  bool hasAltitude : 1;
  bool onGround : 1;
  bool hasTrack : 1;
  uint8_t shapeBits : 4;
  float lat = 0, lon = 0;
  float distanceNm = 0;  // from the center of the query
  int32_t altitudeFt = 0;
  int16_t speedKt = 0;
  int16_t track = 0;         // degrees
  int16_t verticalRate = 0;  // ft/min
  uint16_t positionAge : 14;  // 1/10 s, when received
  uint16_t emergencyBits : 2;

  Shape shape() const { return Shape(shapeBits); }
  Emergency emergency() const { return Emergency(emergencyBits); }

  Aircraft()
      : hasAltitude(false), onGround(false), hasTrack(false), shapeBits(0),
        positionAge(0), emergencyBits(0) {}
};
static_assert(sizeof(Aircraft) == 56, "size changed, check memory use");

struct RadarQuery {
  float lat = 0, lon = 0;
  float radiusNm = 50;
  int minFl = band::kGround, maxFl = band::kUnlimited;
  char always[8] = "";  // this aircraft is kept in spite of the altitude band

  bool accepts(const Aircraft& a) const {
    if (always[0] && !strcmp(a.hex, always)) return true;
    return band::shows(minFl, maxFl, a.onGround, a.hasAltitude, a.altitudeFt);
  }
};
