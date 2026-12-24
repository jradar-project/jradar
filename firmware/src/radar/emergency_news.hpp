// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// Which emergencies has the user already opened? The same aircraft with another code is new again.
// No Arduino code, tested on the PC.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>

#include "radar/aircraft.hpp"

class EmergencyNews {
 public:
  bool isNew(const Aircraft& a) const { return !find(a); }

  void opened(const Aircraft& a, uint32_t now) {
    Seen* s = find(a);
    if (!s) s = std::min_element(seen_, seen_ + kMax, [now](const Seen& l, const Seen& r) { return l.age(now) > r.age(now); });
    memset(s->hex, 0, sizeof(s->hex));
    strncpy(s->hex, a.hex, sizeof(s->hex) - 1);
    s->code = a.emergency();
    s->last = now;
  }

  // Call for each one that is active. After a gap in the signal it is not new, but the next day it is.
  void active(const Aircraft& a, uint32_t now) {
    if (Seen* s = find(a)) s->last = now;
  }
  void forgetOld(uint32_t now) {
    for (auto& s : seen_) {
      if (s.age(now) > kForgetMs) s.hex[0] = 0;
    }
  }

 private:
  static constexpr int kMax = 20;  // twice as many as the tracker knows
  static constexpr uint32_t kForgetMs = 30 * 60000;
  struct Seen {
    char hex[8] = "";
    Emergency code = Emergency::None;
    uint32_t last = 0;
    uint32_t age(uint32_t now) const { return hex[0] ? now - last : UINT32_MAX; }
  };
  Seen* find(const Aircraft& a) const {
    for (auto& s : seen_) {
      if (s.hex[0] && s.code == a.emergency() && !strcmp(s.hex, a.hex)) return &s;
    }
    return nullptr;
  }
  mutable Seen seen_[kMax];
};
