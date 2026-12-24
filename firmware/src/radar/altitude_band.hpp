// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// The displayed altitude band in flight levels (hundreds of feet). GND is the
// lowest level: only with it as the lower limit is ground traffic shown.
//   GND to GND: only ground traffic     GND to 100: ground and up to FL100
//   500 to 500: only above FL400
//   0 to 100:   only flying, to FL100   50 to 100:  only flying in this band
// No Arduino code, tested on the PC.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace band {

constexpr int kGround = -1;
constexpr int kUnlimited = 500;  // shown as ">FL400"
constexpr int kStep = 50;
constexpr int kTop = 400;  // highest level to choose

inline bool valid(int low, int high) {
  if (low == high && (low == kGround || low == kUnlimited)) return true;
  return low >= kGround && low < high && high > 0 && high <= kUnlimited;
}

inline bool shows(int low, int high, bool onGround, bool hasAltitude, int altitudeFt) {
  if (onGround) return low == kGround;
  if (high == kGround) return false;
  if (!hasAltitude) return low <= 0;
  const int level = altitudeFt / 100;
  if (low >= kUnlimited) return level > kTop;
  return (low <= 0 || level >= low) && (high >= kUnlimited || level <= high);
}

inline bool all(int low, int high) { return low == kGround && high >= kUnlimited; }

// All levels to choose from, lowest first.
constexpr int kLower[] = {kGround, 0, 50, 100, 150, 200, 250, 300, 350, kTop, kUnlimited};
constexpr int kUpper[] = {kGround, 50, 100, 150, 200, 250, 300, 350, kTop, kUnlimited};
constexpr int choices(bool upper) { return upper ? 10 : 11; }
constexpr int choice(bool upper, int i) { return upper ? kUpper[i] : kLower[i]; }

// The upper limit is always above the lower one. The one that was changed keeps its
// value and pushes the other one along, one level away. Only GND and >FL400 may be both.
inline void push(int& low, int& high, bool upperChanged) {
  if (valid(low, high)) return;
  if (upperChanged) {
    low = high == kGround ? kGround : high <= kStep ? 0 : high - kStep;
  } else {
    high = low >= kTop ? kUnlimited : (low < 0 ? 0 : low) + kStep;
  }
}

inline void choose(int& low, int& high, bool upper, int level) {
  (upper ? high : low) = level;
  push(low, high, upper);
}

// One level up or down with a button.
inline void step(int& low, int& high, bool upper, bool up) {
  int& value = upper ? high : low;
  int i = 0;
  while (i < choices(upper) - 1 && choice(upper, i) < value) ++i;
  // A level that was typed may be between two of the list.
  i += up ? choice(upper, i) == value : -1;
  if (i < 0 || i >= choices(upper)) return;
  value = choice(upper, i);
  push(low, high, upper);
}

// ---- Scale with two handles ----
// Positions: 0 GND, 1 0 ft, 2 FL50 ... 9 FL400, 10 no limit. Typed levels are between them.
constexpr int kLastPosition = 10;

inline float position(int level) {
  return level == kGround ? 0 : level >= kUnlimited ? kLastPosition : 1 + float(level) / kStep;
}

inline int levelAt(float position, bool upper) {
  if (position < 0.5f) return kGround;
  if (position > 9.5f) return kUnlimited;
  const int level = std::max(0, std::min(kTop, int(std::lround((position - 1) * kStep))));
  return upper && level == 0 ? kStep : level;  // 0 ft is no upper limit
}

enum class Part { Lower, Upper, Both };

// The part of the scale that is under the finger. "step": pixels of one position.
inline Part grabbed(int low, int high, float finger, float step) {
  const float l = position(low), h = position(high);
  if (h - l < 0.5f) return low == kGround ? Part::Upper : Part::Lower;  // both at one end
  if (finger <= l) return Part::Lower;
  if (finger >= h) return Part::Upper;
  const float reach = std::min(16 / step, (h - l) / 3);  // the middle always stays free
  return finger - l < reach ? Part::Lower : h - finger < reach ? Part::Upper : Part::Both;
}

// Moves a part by some positions, from its limit at the beginning of the movement. The
// other limit is the present one: if it was pushed along, it stays where it is.
// A handle stops at the levels of the list, both together keep their distance.
inline void drag(Part part, float moved, int& low, int& high) {
  const float l = position(low), h = position(high);
  if (part == Part::Both) {
    const float steps = std::max(std::ceil(-l), std::min(std::floor(kLastPosition - h), std::round(moved)));
    low = levelAt(l + steps, false);
    high = levelAt(h + steps, true);
    push(low, high, true);
    return;
  }
  const bool upper = part == Part::Upper;
  if (std::fabs(moved) < 0.5f) return;  // a typed level stays until the finger really moves
  choose(low, high, upper, levelAt(std::round((upper ? h : l) + moved), upper));
}

inline void format(char* out, size_t size, int level) {
  if (level == kGround) {
    snprintf(out, size, "GND");
  } else if (level == 0) {
    snprintf(out, size, "0 ft");
  } else if (level >= kUnlimited) {
    snprintf(out, size, ">FL%d", kTop);
  } else {
    snprintf(out, size, "FL%03d", level);
  }
}

}  // namespace band
