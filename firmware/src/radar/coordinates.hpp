// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// Reads and writes coordinates as text. No Arduino code, tested on the PC.
// The web page has the same rules in JavaScript; both are tested with
// firmware/test/data/coordinates.txt.
//
// Two notations, first latitude, then longitude:
//   decimal degrees without letters:  50.0333/8.5706, minus for south and west
//   degrees and minutes with letters: N5002.0/E00834.2, exactly 4 and 5 digits,
//     the letter may also follow the number: 5002.0N/00834.2E
//   whole degrees with letters:       N50/W30, at most 2 and 3 digits, no point
// Between them: spaces, a slash (or comma, as copied from maps) or both.
#pragma once

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace coordinates {

enum class Result { Ok, Invalid, LongitudeMissing, LatDigits, LonDigits, Minutes, Range };

struct Position {
  float lat = 0, lon = 0;
  bool letters = false;  // notation of the input
};

inline Result parse(const char* p, Position& out) {
  double value[2] = {};
  bool letters[2] = {};
  auto skip = [&p] { while (*p == ' ') ++p; };
  skip();
  for (int i = 0; i < 2; ++i) {
    if (i == 1) {
      const char* before = p;
      skip();
      if (*p == '/' || *p == ',') ++p;
      skip();
      if (!*p) return Result::LongitudeMissing;
      if (p == before) return Result::Invalid;
    }
    bool minus = *p == '-';
    const bool sign = minus;
    auto readLetter = [&] {
      const char c = char(toupper((unsigned char)*p));
      if (c != (i ? 'E' : 'N') && c != (i ? 'W' : 'S')) return;
      letters[i] = true;
      minus = c == (i ? 'W' : 'S');
      ++p;
    };
    if (sign) ++p;
    else readLetter();
    char number[16];  // copied: strtod would take an E as an exponent
    size_t n = 0, digits = 0;
    while (isdigit((unsigned char)*p) && n < 8) number[n++] = *p++;
    digits = n;
    if (digits == 0) return Result::Invalid;
    if (*p == '.') {
      number[n++] = *p++;
      if (!isdigit((unsigned char)*p)) return Result::Invalid;
      for (; isdigit((unsigned char)*p); ++p) {
        if (n < sizeof(number) - 1) number[n++] = *p;
      }
    }
    number[n] = 0;
    value[i] = strtod(number, nullptr);
    if (!sign && !letters[i]) readLetter();
    if (letters[i]) {
      const bool whole = n == digits && digits <= size_t(i ? 3 : 2);
      if (!whole) {
        if (digits != size_t(i ? 5 : 4)) return i ? Result::LonDigits : Result::LatDigits;
        const double degrees = std::floor(value[i] / 100);
        const double minutes = value[i] - degrees * 100;
        if (minutes >= 60) return Result::Minutes;
        value[i] = degrees + minutes / 60;
      }
    }
    if (minus) value[i] = -value[i];
  }
  skip();
  if (*p || letters[0] != letters[1]) return Result::Invalid;
  // 85 degrees: near the poles the display would make no sense.
  if (std::fabs(value[0]) > 85 || std::fabs(value[1]) > 180) return Result::Range;
  out = {float(value[0]), float(value[1]), letters[0]};
  return Result::Ok;
}

inline void formatDecimal(char* out, size_t size, float lat, float lon) {
  snprintf(out, size, "%.4f / %.4f", lat, lon);
}

// Degrees and minutes, as in a flight management system.
inline void formatMinutes(char* out, size_t size, float lat, float lon) {
  // Tenths of minutes, rounded first, so that 60.0 minutes never appear.
  const long a = std::lround(std::fabs(double(lat)) * 600);
  const long o = std::lround(std::fabs(double(lon)) * 600);
  snprintf(out, size, "%c%02ld%02ld.%ld/%c%03ld%02ld.%ld", lat < 0 ? 'S' : 'N', a / 600,
           a % 600 / 10, a % 10, lon < 0 ? 'W' : 'E', o / 600, o % 600 / 10, o % 10);
}

}  // namespace coordinates
