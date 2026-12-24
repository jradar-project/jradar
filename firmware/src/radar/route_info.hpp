// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// Departure and arrival of a callsign from the SD card. The table can be wrong, so
// a route is given only if the position of the aircraft fits.
#pragma once

#include "radar/aircraft.hpp"

namespace route_info {

struct Route {
  char codes[32];   // "FRA > HAM", with all stops; IATA codes, otherwise ICAO
  char cities[64];  // "Frankfurt > Hamburg", only the ends
};

void begin();  // again after the SD card was read
// nullptr if unknown. Reads the card (about 40 ms) only when the callsign changes.
const Route* of(const Aircraft& a);

}  // namespace route_info
