// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// The aircraft symbols: small pictures with soft edges in 64 directions, made by
// tools/make_symbols.py. No Arduino code, tested on the PC.
#pragma once

#include <cmath>
#include <cstdint>

#include "radar/aircraft.hpp"

namespace symbols {

#include "ui/symbol_data.inc"

constexpr int kSteps = 64, kStored = 9;

inline int half(Picture p) { return kPicture[p].half; }  // pixels around the middle

inline int stepOf(float degrees) {
  return int(std::lround(degrees * kSteps / 360)) & (kSteps - 1);
}

// "far": large range, everything is smaller. Wide-body jets differ by their shape:
// planes have a tail, arrows a straight end.
inline Picture choose(Shape shape, bool planes, bool far) {
  if (far) {
    switch (shape) {
      case Shape::Heavy: return planes ? FarPlaneHeavy : FarArrowHeavy;
      case Shape::Large:
      case Shape::Unknown: return planes ? FarPlaneLarge : FarArrowLarge;
      case Shape::Helicopter: return FarHelicopter;
      default: return planes ? FarPlaneSmall : FarArrowSmall;
    }
  }
  switch (shape) {
    case Shape::Heavy: return planes ? PlaneHeavy : ArrowHeavy;
    case Shape::Small: return planes ? PlaneSmall : ArrowSmall;
    case Shape::Fast: return Fast;
    case Shape::Light: return Light;
    case Shape::Glider: return Glider;
    case Shape::Helicopter: return Helicopter;
    case Shape::Drone: return Drone;
    default: return planes ? PlaneLarge : ArrowLarge;
  }
}

// How much of a pixel is covered, 0 to 15. u to the right, v down from the middle.
inline uint8_t cover(Picture p, int step, int u, int v) {
  const int h = kPicture[p].half, n = 2 * h + 1;
  if (u < -h || u > h || v < -h || v > h) return 0;
  // Stored is only the first eighth of the circle: turn back, then mirror.
  for (int quarter = step / (kSteps / 4); quarter > 0; --quarter) {
    const int t = u;
    u = v;
    v = -t;
  }
  int stored = step % (kSteps / 4);
  if (stored >= kStored) {
    stored = kSteps / 4 - stored;
    const int t = u;
    u = -v;
    v = -t;
  }
  const int size = (n * n + 1) / 2, at = (v + h) * n + u + h;
  const uint8_t two = kPixels[kPicture[p].offset + stored * size + at / 2];
  return at % 2 ? two & 15 : two >> 4;
}

}  // namespace symbols
