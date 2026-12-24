// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
#include "radar/route_info.hpp"

#include <Arduino.h>

#include "board/sd_card.hpp"
#include "card/tables.hpp"
#include "radar/geo.hpp"
#include "radar/map_layer.hpp"
#include "radar/route_fit.hpp"

namespace route_info {
namespace {

card::RouteTable table;
char callsign[sizeof(Aircraft::callsign)] = "";
Route route;
bool known = false;

bool look(const Aircraft& a) {
  uint16_t numbers[4];
  const int n = table.find(a.callsign, numbers);
  if (n < 2) return false;
  route = {};
  route_fit::Point at[4];
  size_t used = 0;
  char first[24] = "";
  for (int i = 0; i < n; ++i) {
    card::RouteTable::Stop s;
    if (!table.stop(numbers[i], s)) return false;
    at[i] = {s.lat, s.lon};
    char iata[4] = "";
    map_layer::iataOf(s.icao, iata);
    used += snprintf(route.codes + used, sizeof(route.codes) - used, "%s%s", i ? " > " : "", iata[0] ? iata : s.icao);
    if (used >= sizeof(route.codes)) return false;
    char* name = s.city[0] ? s.city : s.name;
    if (char* river = strstr(name, "-am-")) *river = 0;  // Frankfurt-am-Main is too long
    if (i == 0) strlcpy(first, name, sizeof(first));
    if (i == n - 1) snprintf(route.cities, sizeof(route.cities), "%s > %.36s", first, name);
  }
  return route_fit::fits(at, n, {a.lat, a.lon});
}

}  // namespace

void begin() {
  callsign[0] = 0;
  known = false;
  table = {};
  if (sd_card::has(sd_card::Routes)) table.open(sd_card::file(sd_card::Routes));
}

const Route* of(const Aircraft& a) {
  if (strcmp(callsign, a.callsign)) {
    strlcpy(callsign, a.callsign, sizeof(callsign));
    known = callsign[0] && look(a);
  }
  return known ? &route : nullptr;
}

}  // namespace route_info
