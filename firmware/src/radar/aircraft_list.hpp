// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// List of aircraft with a fixed capacity in memory that only allows access to
// whole 32-bit words. The ESP32 has about 45 KB of it which nothing else can
// use, while normal memory is very short. So elements are always copied word by
// word; there are no references to them. No Arduino code, tested on the PC.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>

#ifdef ESP_PLATFORM
#include <esp_heap_caps.h>
#endif

#include "radar/aircraft.hpp"

class AircraftList {
 public:
  explicit AircraftList(size_t capacity) : capacity_(capacity) {}
  AircraftList(const AircraftList&) = delete;
  AircraftList& operator=(const AircraftList&) = delete;
  ~AircraftList() { free(words_); }

  // Without memory the list simply stays empty.
  bool allocate() {
    const size_t bytes = capacity_ * sizeof(Aircraft);
#ifdef ESP_PLATFORM
    words_ = static_cast<uint32_t*>(heap_caps_malloc(bytes, MALLOC_CAP_32BIT));
#else
    words_ = static_cast<uint32_t*>(malloc(bytes));
#endif
    return words_ != nullptr;
  }

  size_t size() const { return size_; }
  bool empty() const { return size_ == 0; }
  size_t capacity() const { return words_ ? capacity_ : 0; }
  void clear() { size_ = 0; }
  const void* address() const { return words_; }

  Aircraft get(size_t i) const {
    Aircraft a;
    uint32_t w[kWords];
    const volatile uint32_t* p = words_ + i * kWords;
    for (size_t k = 0; k < kWords; ++k) w[k] = p[k];
    memcpy(static_cast<void*>(&a), w, sizeof(a));
    return a;
  }
  void set(size_t i, const Aircraft& a) {
    uint32_t w[kWords];
    memcpy(w, &a, sizeof(a));
    volatile uint32_t* p = words_ + i * kWords;
    for (size_t k = 0; k < kWords; ++k) p[k] = w[k];
  }
  bool add(const Aircraft& a) {
    if (size_ >= capacity()) return false;
    set(size_++, a);
    return true;
  }
  void swap(AircraftList& o) {
    uint32_t* w = words_;
    words_ = o.words_;
    o.words_ = w;
    const size_t s = size_, c = capacity_;
    size_ = o.size_;
    capacity_ = o.capacity_;
    o.size_ = s;
    o.capacity_ = c;
  }

 private:
  static constexpr size_t kWords = sizeof(Aircraft) / 4;
  static_assert(sizeof(Aircraft) % 4 == 0, "whole words needed");
  size_t capacity_;
  size_t size_ = 0;
  uint32_t* words_ = nullptr;
};
