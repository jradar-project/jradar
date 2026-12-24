// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
#include "input/input.hpp"

bool Input::simulate(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint32_t ms) {
  if (sim_.active) return false;
  sim_ = {true, x0, y0, x1, y1, 0, ms, false};
  return true;
}

RawTouch Input::sample() {
  if (sim_.active) {
    const uint32_t now = millis();
    if (!sim_.started) {  // clock starts with the first sample
      sim_.started = true;
      sim_.start = now;
    }
    const uint32_t t = now - sim_.start;
    if (t < sim_.ms) {
      const float f = float(t) / sim_.ms;
      return screenToRaw(sim_.x0 + (sim_.x1 - sim_.x0) * f,
                         sim_.y0 + (sim_.y1 - sim_.y0) * f);
    }
    sim_.active = false;
    return screenToRaw(sim_.x1, sim_.y1);  // last sample: exact end position
  }
  RawTouch r;
  if (!driver_.read(r)) ++busErrors_;
  return r;
}

void Input::service() {
  const uint32_t now = millis();
  if (now - lastSample_ < kPollMs) return;
  lastSample_ = now;
  update();
  if (count_ == kQueue) {  // full: overwrite the newest, keep the order
    queue_[(head_ + count_ - 1) % kQueue] = pointer_;
  } else {
    queue_[(head_ + count_++) % kQueue] = pointer_;
  }
}

bool Input::next(Pointer& out) {
  if (count_ == 0) {
    out = pointer_;
    return false;
  }
  out = queue_[head_];
  head_ = (head_ + 1) % kQueue;
  return --count_ > 0;
}

void Input::update() {
#if CYD_DEBUG
  const char* source = sim_.active ? "sim" : "finger";
#endif
  const RawTouch r = sample();
  const bool wasDown = pointer_.down;
  if (r.down) {
    releaseCount_ = 0;
    pointer_.down = true;
    rawToScreen(r, pointer_.x, pointer_.y);
  } else if (pointer_.down && ++releaseCount_ >= kReleaseSamples) {
    pointer_.down = false;
    releaseCount_ = 0;
  }
#if CYD_DEBUG
  if (logging_ && pointer_.down != wasDown) {
    if (pointer_.down) {
      Serial.printf("touch down %d,%d %s\n", pointer_.x, pointer_.y, source);
    } else {
      Serial.printf("touch up %d,%d\n", pointer_.x, pointer_.y);
    }
  }
#else
  (void)wasDown;
#endif
}
