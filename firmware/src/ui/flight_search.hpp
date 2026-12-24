// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// Looks up aircraft worldwide, shows what was found and follows the chosen one.
#pragma once

#include <vector>

#include "favorites.hpp"
#include "radar/client.hpp"

namespace flight_search {

void begin(AdsbClient& client);
// Opens the result screen. With "direct" a single hit is followed at once.
void open(const char* title, std::vector<AdsbClient::Lookup> lookups,
          const settings::Radar& view, bool direct);
// Asks for a flight or aircraft, then searches in the favorites and worldwide.
void ask();
// The lookups for a text, empty if it cannot be one.
std::vector<AdsbClient::Lookup> lookupsFor(const char* text);
void show(const favorites::View& v);     // at once
void show(const favorites::Traffic& t);  // searches worldwide and follows it

}  // namespace flight_search
