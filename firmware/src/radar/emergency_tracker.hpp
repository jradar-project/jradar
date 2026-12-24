// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// Remembers aircraft with squawk 7500, 7600 or 7700. An entry counts only after
// two requests in a row, because codes are sometimes set or received by mistake.
// No Arduino code, tested on the PC.
#pragma once

#include <algorithm>
#include <vector>

#include "radar/aircraft.hpp"
#include "radar/aircraft_list.hpp"

class EmergencyTracker {
 public:
  struct Entry {
    Aircraft aircraft;
    uint32_t receivedMs = 0;
    uint8_t hits = 0, misses = 0;
    bool confirmed() const { return hits >= 2; }
  };

  // Result of one request for one code. Returns true if something is waiting
  // for its confirmation.
  bool update(Emergency code, const AircraftList& found, uint32_t now) {
    for (auto& e : entries_) {
      if (e.aircraft.emergency() == code) ++e.misses;  // taken back below
    }
    for (size_t i = 0; i < found.size(); ++i) {
      const Aircraft a = found.get(i);
      if (a.onGround || a.emergency() != code) continue;
      auto e = std::find_if(entries_.begin(), entries_.end(), [&](const Entry& x) {
        return !strcmp(x.aircraft.hex, a.hex);
      });
      if (e == entries_.end()) {
        if (entries_.size() >= kMax) continue;
        entries_.push_back({});
        e = entries_.end() - 1;
      }
      e->aircraft = a;
      e->receivedMs = now;
      e->misses = 0;
      if (e->hits < 2) ++e->hits;
    }
    // Unconfirmed ones go at once, confirmed ones after two misses.
    entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
                                  [](const Entry& e) {
                                    return e.misses >= (e.confirmed() ? 2 : 1);
                                  }),
                   entries_.end());
    return std::any_of(entries_.begin(), entries_.end(),
                       [](const Entry& e) { return !e.confirmed(); });
  }

  const std::vector<Entry>& entries() const { return entries_; }
  void clear() { entries_.clear(); }

 private:
  static constexpr size_t kMax = 10;
  std::vector<Entry> entries_;
};
