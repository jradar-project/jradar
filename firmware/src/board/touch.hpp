// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// CST820 capacitive touch controller, polled over I2C.
#pragma once

#include <Arduino.h>
#include <Wire.h>

// Position as reported by the controller: portrait, x 0..239, y 0..319.
struct RawTouch {
  bool down = false;
  int16_t x = 0;
  int16_t y = 0;
};

class TouchDriver {
 public:
  bool begin() {
    pinMode(kRst, OUTPUT);
    digitalWrite(kRst, LOW);
    delay(10);
    digitalWrite(kRst, HIGH);
    delay(300);
    Wire.begin(kSda, kScl, 400000);
    Wire.setTimeOut(20);
    Wire.beginTransmission(kAddr);
    Wire.write(0xFE);  // disable automatic sleep
    Wire.write(0xFF);
    return Wire.endTransmission() == 0;
  }

  // Returns false on a bus error; out is then "not touched".
  bool read(RawTouch& out) {
    out = RawTouch{};
    Wire.beginTransmission(kAddr);
    Wire.write(0x02);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom(kAddr, uint8_t(5)) != 5) return false;
    uint8_t d[5];
    for (auto& b : d) b = Wire.read();
    out.down = (d[0] & 0x0F) != 0;
    out.x = ((d[1] & 0x0F) << 8) | d[2];
    out.y = ((d[3] & 0x0F) << 8) | d[4];
    return true;
  }

 private:
  static constexpr uint8_t kAddr = 0x15;
  static constexpr int kSda = 33, kScl = 32, kRst = 25;
};
