// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
#include "memory_watch.hpp"

#if CYD_DEBUG

#include <esp_timer.h>

namespace memory_watch {
namespace {

constexpr int kMaxDips = 24;
constexpr uint32_t kGapMs = 200;  // shorter breaks do not end a dip
Dip dips[kMaxDips];
volatile int count = 0;
bool inside = false;
uint32_t lastLow = 0;
volatile uint32_t limit = 36000;
const char* volatile doing[kSlots] = {"-", "-"};
volatile int screenCount = 0;

void look(void*) {
  const uint32_t free = heap_caps_get_free_size(MALLOC_CAP_8BIT);
  if (free >= limit) {
    if (inside && millis() - lastLow > kGapMs) {
      dips[count % kMaxDips].lengthMs = lastLow - dips[count % kMaxDips].atMs;
      count = count + 1;
      inside = false;
    }
    return;
  }
  Dip& d = dips[count % kMaxDips];
  if (!inside) {
    d = {};
    d.atMs = millis();
    d.free = UINT32_MAX;
  }
  inside = true;
  lastLow = millis();
  if (free >= d.free) return;
  d.free = free;
  d.largest = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
  for (int i = 0; i < kSlots; ++i) d.doing[i] = doing[i];
  d.screens = screenCount;
}

}  // namespace

void begin() {
  esp_timer_create_args_t args = {};
  args.callback = look;
  args.name = "memory";
  esp_timer_handle_t timer;
  if (esp_timer_create(&args, &timer) == ESP_OK) esp_timer_start_periodic(timer, 1000);
}

void mark(Slot slot, const char* text) { doing[slot] = text; }

void screens(int change) { screenCount = screenCount + change; }

void setLimit(uint32_t free) {
  limit = free;
  count = 0;
}

void print() {
  const int n = count;
  for (int i = n > kMaxDips ? n - kMaxDips : 0; i < n; ++i) {
    const Dip& d = dips[i % kMaxDips];
    Serial.printf("dip at %u ms for %u ms: free %u largest %u, net %s, ui %s, screens %d\n",
                  (unsigned)d.atMs, (unsigned)d.lengthMs, (unsigned)d.free, (unsigned)d.largest,
                  d.doing[Net], d.doing[Ui], d.screens);
  }
  Serial.printf("dips below %u: %d\n", (unsigned)limit, n);
}

}  // namespace memory_watch

#endif
