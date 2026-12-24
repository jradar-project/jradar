// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// Turns what somebody types into lookups: flight number (LH123), callsign
// (DLH4AB) or registration (D-AIUJ, also without the hyphen).
// No Arduino code, tested on the PC.
#pragma once

#include <cctype>
#include <cstring>
#include <string>
#include <vector>

#include "radar/airline_codes.hpp"

namespace flight_number {

struct Guess {
  bool registration;  // otherwise a callsign
  std::string text;
};

// Capital letters, digits and hyphens only; empty if anything else is in it.
inline std::string normalize(const char* s) {
  std::string out;
  for (; *s; ++s) {
    const unsigned char c = *s;
    if (c == ' ') continue;
    if (c >= 0x80 || (!isalnum(c) && c != '-')) return "";
    out += char(toupper(c));
  }
  return out;
}

inline std::vector<Guess> guesses(const char* input) {
  std::vector<Guess> out;
  const std::string s = normalize(input);
  if (s.size() < 2 || s.size() > 10) return out;
  auto add = [&out](bool registration, const std::string& text) {
    for (const auto& g : out) {
      if (g.registration == registration && g.text == text) return;
    }
    if (out.size() < 6) out.push_back({registration, text});
  };
  if (s.find('-') != std::string::npos) {
    add(true, s);
    return out;
  }

  // N315L is much more likely an American registration than a flight of "N3".
  const bool american = s[0] == 'N' && s.size() > 1 && isdigit((unsigned char)s[1]);
  if (american) add(true, s);

  // Two characters of the airline, one to four digits, sometimes a letter.
  size_t digits = 2;
  while (digits < s.size() && isdigit((unsigned char)s[digits])) ++digits;
  const bool number = digits > 2 && digits <= 6 && s.size() - digits <= 1 &&
                      (digits == s.size() || isalpha((unsigned char)s[digits]));
  if (number) {
    size_t zeros = 2;
    while (zeros < digits - 1 && s[zeros] == '0') ++zeros;
    for (const auto& code : kAirlineCodes) {
      if (s.compare(0, 2, code, 2) == 0) add(false, std::string(code + 2) + s.substr(zeros));
    }
  }
  if (s.size() >= 3) add(false, s);

  // Registration typed without hyphen.
  static constexpr const char* kPrefixes[] = {
      "D",  "F",  "G",  "B",  "C",  "I",  "M",  "HB", "OE", "PH", "OO", "LX", "SE", "LN", "OY",
      "OH", "EI", "EC", "CS", "SP", "OK", "OM", "HA", "YR", "LZ", "YL", "ES", "LY", "TF", "9H",
      "SX", "TC", "4X", "SU", "A6", "A7", "A4", "9K", "HZ", "VT", "9V", "9M", "HS", "PK", "VH",
      "ZK", "ZS", "UR", "RA", "EW", "4O", "9A", "YU", "Z3", "S5", "E7", "T7", "VP", "VQ", "5B",
      "LV", "PP", "PR", "PT", "XA", "CC", "HK"};
  for (const char* p : kPrefixes) {
    const size_t n = strlen(p);
    if (s.compare(0, n, p) == 0 && s.size() - n >= 3 && s.size() - n <= 5) {
      add(true, s.substr(0, n) + "-" + s.substr(n));
    }
  }
  if (!american && s.size() >= 4) add(true, s);  // some countries use no hyphen
  return out;
}

}  // namespace flight_number
