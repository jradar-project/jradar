// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// Asks for a place: an airport or a city by code or name (from the SD card, found
// while typing), or coordinates. A key changes between both keyboards.
#pragma once

#include "settings.hpp"
#include "ui/ui.hpp"

namespace place_search {

bool available();  // are there names?
// Shows the chosen place on the radar until the home button is tapped. With
// "asCenter" it becomes the stored center. "after" leaves the pages of the search.
void ask(bool asCenter, void (*after)() = ui::home);

}  // namespace place_search
