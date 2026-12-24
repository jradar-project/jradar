// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// Reads what was typed into the scratchpad of the MCDU pages. No Arduino code,
// tested on the PC.
#pragma once

#include <cctype>
#include <cstdlib>
#include <cstring>

#include "radar/altitude_band.hpp"

namespace mcdu_entry {

enum class Result { Ok, Format, Range };

inline bool digits(const char* s, size_t least, size_t most) {
  const size_t n = strlen(s);
  if (n < least || n > most) return false;
  for (; *s; ++s) {
    if (!isdigit((unsigned char)*s)) return false;
  }
  return true;
}

// "FL240", "240" or "GND". Not in feet: one meaning for every number.
inline Result level(const char* s, bool upper, int& out) {
  if (!strcmp(s, "GND")) {
    out = band::kGround;
    return Result::Ok;
  }
  if (!strncmp(s, "FL", 2)) s += 2;
  if (!digits(s, 1, 3)) return Result::Format;
  const long fl = strtol(s, nullptr, 10);
  if (fl > 600 || (upper && fl == 0)) return Result::Range;
  out = fl > band::kTop ? band::kUnlimited : int(fl);  // as lower limit: only above FL400
  return Result::Ok;
}

// A number between two limits, with or without the unit "NM".
inline Result number(const char* s, double low, double high, double& out) {
  const size_t n = strspn(s, "0123456789.");  // strtod would take 1E1, too
  if (s[n] && strcmp(s + n, "NM")) return Result::Format;
  char* end;
  const double value = strtod(s, &end);
  if (!n || end != s + n) return Result::Format;
  if (value < low || value > high) return Result::Range;
  out = value;
  return Result::Ok;
}

// Without spaces: "FL 300" and "50 NM" are fine, too.
inline void compact(const char* in, char* out, size_t size) {
  size_t n = 0;
  for (; *in && n + 1 < size; ++in) {
    if (*in != ' ') out[n++] = *in;
  }
  out[n] = 0;
}

}  // namespace mcdu_entry
