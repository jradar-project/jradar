// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
#include "power_watch.hpp"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_system.h>

namespace power_watch {
namespace {

constexpr uint8_t kStarts = 3;
constexpr uint32_t kLastedMs = 60000;
bool isWeak = false, counted = false;

void store(uint8_t starts) {
  Preferences p;
  if (!p.begin("cyd_power", false)) return;
  if (p.getUChar("starts", 0) != starts) p.putUChar("starts", starts);
  p.end();
}

}  // namespace

void begin() {
  const auto reason = esp_reset_reason();
  if (reason != ESP_RST_POWERON && reason != ESP_RST_BROWNOUT) {  // restarted by the user or an error
    store(0);
    return;
  }
  Preferences p;
  uint8_t starts = 1;
  if (p.begin("cyd_power", false)) {
    starts = p.getUChar("starts", 0) + 1;
    p.end();
  }
  starts = min(starts, kStarts);  // not written again while it restarts all the time
  store(starts);
  counted = true;
  isWeak = reason == ESP_RST_BROWNOUT || starts >= kStarts;
  Serial.printf("power: short starts %u, weak %d\n", starts, isWeak);
}

void poll() {
  if (!counted || millis() < kLastedMs) return;
  counted = false;
  store(0);
}

bool weak() { return isWeak; }

void dismiss() {
  isWeak = false;
  if (counted) store(0);
  counted = false;
}

#if CYD_DEBUG
void test() { isWeak = true; }
#endif

}  // namespace power_watch
