// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// Two kinds of favorites:
//   views:   what the map shows (center, range, altitude band, display options);
//            one is shown at a time
//   traffic: flights (callsign) and aircraft (registration) of interest,
//            independent of the view; the marked ones stand out on the radar
#pragma once

#include <Arduino.h>

#include <vector>

#include "settings.hpp"

namespace favorites {

struct View {
  uint16_t id = 0;  // stays the same as long as the favorite exists
  int16_t minFl = -1, maxFl = 500;
  uint16_t options = 1;  // bit 0: range rings
  char name[32] = "";    // UTF-8
  float lat = 0, lon = 0;
  float rangeNm = 50;
  settings::NamedPlace place;  // new in version 3

  bool rings() const { return options & 1; }
  settings::Radar radar() const;
  void set(const settings::Radar& r, bool rings);
};

enum class Kind : uint8_t { Flight, Aircraft };

struct Traffic {
  uint16_t id = 0;
  Kind kind = Kind::Flight;
  bool marked = true;
  char name[32] = "";
  char target[12] = "";  // callsign or registration
};

constexpr size_t kMax = 20;  // of each kind

void load();

const std::vector<View>& views();  // sorted by name
const std::vector<Traffic>& traffic();
const View* findView(uint16_t id);
const Traffic* findTraffic(uint16_t id);

bool valid(const View& v);
bool valid(const Traffic& t);
// Adds (id 0) or replaces. Returns the id, or 0 if the list is full, the id is
// unknown or the content is not valid.
uint16_t save(View v);
uint16_t save(Traffic t);
bool removeView(uint16_t id);
bool removeTraffic(uint16_t id);

// The entry for an aircraft, or nullptr.
const Traffic* match(const char* callsign, const char* registration);

#if CYD_DEBUG
int oldEntries();  // in the list of version 0.5, -1: there is none
void useTestList();  // empty, nothing is stored until the next restart
#endif

}  // namespace favorites
