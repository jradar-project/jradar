// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// Colors to choose from for the aircraft and the range rings. Compiles on the PC.
// Red, orange, pink and gray are missing on purpose: on the radar they mean
// emergency, rescue vehicle, favorite and ground traffic. Checked with OKLab: every
// color differs clearly from those four and from the other ones.
// web/index.html has the same list, test_web.js compares them.
#pragma once

#include <cstdint>

namespace palette {

struct Color {
  const char* name;       // on a dark background
  const char* lightName;  // the darker shade for a light one
  uint32_t onDark, onLight;
};
constexpr Color kColors[] = {
    {"White", "Black", 0xFFFFFF, 0x101820},
    {"Cream", "Umber", 0xFFEBB0, 0x453707},
    {"Yellow", "Yellow", 0xFFD23F, 0x9C7400},
    {"Lemon", "Olive", 0xEEFF4A, 0x7E8500},
    {"Lime", "Lime", 0xA8F02C, 0x3F8F00},
    {"Green", "Green", 0x35D455, 0x00571A},
    {"Mint", "Mint", 0xA6F7CC, 0x3E9672},
    {"Turquoise", "Turquoise", 0x1FD6B4, 0x006E6E},
    {"Cyan", "Cyan", 0x2FE0FF, 0x0090B4},
    {"Ice", "Petrol", 0xC2E9FF, 0x1E4B66},
    {"Sky", "Sky", 0x74B9FF, 0x3C82E0},
    {"Blue", "Blue", 0x3F86FF, 0x1236C4},
    {"Indigo", "Indigo", 0x8A8CFF, 0x3A2C8C},
    {"Violet", "Violet", 0xB46BFF, 0x7A2CE0},
    {"Lavender", "Lavender", 0xDCC8FF, 0x8E72C0},
    {"Sand", "Brown", 0xCFA878, 0x8A4F1C},
};
constexpr int kCount = sizeof(kColors) / sizeof(kColors[0]);

// Stored choice: 0 is the color of the theme, then the colors from 1 on.
constexpr bool valid(int choice) { return choice >= 0 && choice <= kCount; }
constexpr const char* name(int choice, bool dark) {
  return choice == 0 ? "Theme" : dark ? kColors[choice - 1].name : kColors[choice - 1].lightName;
}
constexpr uint32_t color(int choice, bool dark) {
  return dark ? kColors[choice - 1].onDark : kColors[choice - 1].onLight;
}
// Rings are thin and lie below the aircraft: closer to the background.
constexpr uint32_t ring(int choice, bool dark, uint32_t background) {
  uint32_t result = 0;
  for (int shift = 0; shift <= 16; shift += 8) {
    const uint32_t c = color(choice, dark) >> shift & 255, b = background >> shift & 255;
    result |= (c * 45 + b * 55) / 100 << shift;
  }
  return result;
}

}  // namespace palette
