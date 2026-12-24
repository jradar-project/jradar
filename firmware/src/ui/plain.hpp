// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// The built-in fonts contain only ASCII: replaces umlauts and accents.
#pragma once

#include <string>

namespace ui {

inline std::string plain(const char* s) {
  // UTF-8 C3 80 to C3 BF, the letters of Latin-1.
  static constexpr const char* kLatin[64] = {
      "A", "A", "A", "A", "Ae", "A", "AE", "C", "E", "E", "E", "E", "I", "I", "I", "I",
      "D", "N", "O", "O", "O", "O", "Oe", "x", "O", "U", "U", "U", "Ue", "Y", "Th", "ss",
      "a", "a", "a", "a", "ae", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i",
      "d", "n", "o", "o", "o", "o", "oe", ":", "o", "u", "u", "u", "ue", "y", "th", "y"};
  std::string out;
  for (auto p = reinterpret_cast<const unsigned char*>(s); *p;) {
    if (*p < 0x80) {
      out += char(*p++);
    } else if (*p == 0xC3 && p[1] >= 0x80 && p[1] < 0xC0) {
      out += kLatin[p[1] - 0x80];
      p += 2;
    } else {
      ++p;
      while ((*p & 0xC0) == 0x80) ++p;
      out += '?';
    }
  }
  return out;
}

}  // namespace ui
