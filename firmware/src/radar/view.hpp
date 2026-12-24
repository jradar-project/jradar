// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// What the radar shows: the regular view from the settings, or temporarily a
// view that follows one aircraft or was moved with the finger. Only the regular view is stored.
#pragma once

#include "radar/aircraft.hpp"
#include "radar/client.hpp"
#include "settings.hpp"

namespace view {

void begin(AdsbClient& client);

// Center, range and altitude band of the present view.
const settings::Radar& active();
// Changes range and altitude band of the present view (stored if regular).
void change(const settings::Radar& r);
// Sets the regular view and ends following.
void setRegular(const settings::Radar& r);

// Follows an aircraft, with the present range unless another view is given.
// "only": show no other aircraft.
void follow(const Aircraft& a, uint32_t receivedMs, bool only = false);
void follow(const Aircraft& a, uint32_t receivedMs, bool only, const settings::Radar& r);
void backToRegular();
// Ends following, but stays there: like a map that was moved with the finger.
void stopFollowing();

// Another center for the regular view, not stored: the map was dragged. Not
// while following. New aircraft are requested with moveDone().
void move(float lat, float lon);
void moveDone();
// This aircraft (address, or empty) is received at every altitude: the selected one.
void keep(const char* hex);
// Requests aircraft at all altitudes, while the limits are being changed.
void allAltitudes(bool on);
// The same for a place with a name, or coordinates (empty name).
void moveTo(float lat, float lon, const char* name);
bool moved();

struct Followed {
  Aircraft aircraft;        // last known data
  uint32_t receivedMs = 0;  // when they were received
  bool only = false;
};
const Followed* followed();   // nullptr in the regular view
bool lost();                  // no news for some time

// Call about once per second: moves the center. "seen" is the followed aircraft
// in the newest data, or nullptr if it is not in there.
void update(const Aircraft* seen, uint32_t receivedMs);

// Position now, assuming that the aircraft flies straight on.
void positionNow(const Aircraft& a, uint32_t receivedMs, float& lat, float& lon);

}  // namespace view
