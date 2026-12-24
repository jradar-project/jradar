// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// Positions relative to a center, in nautical miles.
#pragma once

#include <cmath>

namespace geo {

constexpr float kDegToRad = 0.017453292519943295f;

struct Offset {
  float east = 0, north = 0;  // NM
  float distance() const { return std::sqrt(east * east + north * north); }
};

// Azimuthal equidistant projection: true distance and bearing from the center.
inline Offset offset(double lat0, double lon0, double lat, double lon) {
  constexpr double k = 0.017453292519943295;
  constexpr double kEarthNm = 3440.065;
  const double p0 = lat0 * k, p1 = lat * k, dl = (lon - lon0) * k;
  const double sp = std::sin((p1 - p0) / 2), sl = std::sin(dl / 2);
  const double h = sp * sp + std::cos(p0) * std::cos(p1) * sl * sl;
  const double d = 2 * kEarthNm * std::asin(std::sqrt(h > 1 ? 1 : h));
  const double y = std::sin(dl) * std::cos(p1);
  const double x = std::cos(p0) * std::sin(p1) - std::sin(p0) * std::cos(p1) * std::cos(dl);
  const double b = std::atan2(y, x);
  return {float(d * std::sin(b)), float(d * std::cos(b))};
}

// Position after flying straight on.
inline Offset advance(Offset o, float speedKt, float trackDeg, float seconds) {
  const float d = speedKt * seconds / 3600.0f;
  o.east += d * std::sin(trackDeg * kDegToRad);
  o.north += d * std::cos(trackDeg * kDegToRad);
  return o;
}

}  // namespace geo
