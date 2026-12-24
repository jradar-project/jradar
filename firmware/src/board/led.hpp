// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// RGB LED next to the display. The pins are active low, so without this the
// LED is on. Which pin has which color is not known.
#pragma once

#include <Arduino.h>

namespace led {

constexpr uint8_t kPins[] = {4, 16, 17};

inline void set(bool pin4, bool pin16, bool pin17) {
  digitalWrite(4, !pin4);
  digitalWrite(16, !pin16);
  digitalWrite(17, !pin17);
}

inline void begin() {
  for (uint8_t p : kPins) {
    digitalWrite(p, HIGH);  // off before it becomes an output
    pinMode(p, OUTPUT);
  }
  set(false, false, false);
}

}  // namespace led
