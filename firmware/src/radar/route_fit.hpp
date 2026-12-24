// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// Can an aircraft at this place be on this route? No Arduino code, tested on the PC.
#pragma once

#include "radar/geo.hpp"

namespace route_fit {

struct Point {
  float lat, lon;
};

// Flights deviate from the shortest way: around closed areas, with the wind, in the
// holding. Allowed are 20 % and 100 NM more on one of the legs.
inline bool fits(const Point* stops, int count, Point p) {
  auto distance = [](Point a, Point b) { return geo::offset(a.lat, a.lon, b.lat, b.lon).distance(); };
  for (int i = 0; i + 1 < count; ++i) {
    const float leg = distance(stops[i], stops[i + 1]);
    if (distance(stops[i], p) + distance(p, stops[i + 1]) <= leg * 1.2f + 100) return true;
  }
  return false;
}

}  // namespace route_fit
