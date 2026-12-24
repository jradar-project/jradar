// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// Touch position for the UI. Real and simulated touches enter at the same
// point: as RawTouch, before mapping and debouncing. Gestures are left to LVGL.
#pragma once

#include "board/touch.hpp"

struct Pointer {
  bool down = false;
  int16_t x = 0, y = 0;  // screen position, keeps the last value after release
};

// Mapping for display rotation 1 (landscape, 320x240).
constexpr int16_t kScreenW = 320, kScreenH = 240;
inline void rawToScreen(const RawTouch& r, int16_t& x, int16_t& y) {
  x = constrain(r.y, 0, kScreenW - 1);
  y = constrain(kScreenH - 1 - r.x, 0, kScreenH - 1);
}
inline RawTouch screenToRaw(int16_t x, int16_t y) {
  RawTouch r;
  r.down = true;
  r.x = kScreenH - 1 - y;
  r.y = x;
  return r;
}

class Input {
 public:
  static constexpr uint32_t kPollMs = 15;

  bool begin() { return driver_.begin(); }
  uint32_t busErrors() const { return busErrors_; }

  // Debug log of touch positions. Switch off while a password is typed.
  void setLogging(bool on) { logging_ = on; }

  // Takes a sample if one is due. Call also during long work such as drawing,
  // so that short taps are not lost.
  void service();
  // Oldest state not yet seen by the UI. Returns true if there are more.
  bool next(Pointer& out);

  // Plays a touch from one screen position to another. Ignored if one runs.
  bool simulate(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint32_t ms);

 private:
  void update();
  RawTouch sample();

  static constexpr int kReleaseSamples = 2;  // debounce

  TouchDriver driver_;
  Pointer pointer_;
  uint32_t lastSample_ = 0;
  static constexpr int kQueue = 16;  // 240 ms
  Pointer queue_[kQueue];
  int head_ = 0, count_ = 0;
  uint32_t busErrors_ = 0;
  int releaseCount_ = 0;
  bool logging_ = true;

  struct {
    bool active = false;
    int16_t x0, y0, x1, y1;
    uint32_t start, ms;
    bool started;
  } sim_;
};
