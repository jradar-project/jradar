// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// All colors of the user interface in one place.
#pragma once

#include <lvgl.h>

struct Theme {
  const char* name;
  bool dark;             // base style of the LVGL widgets
  uint32_t background;   // 0xRRGGBB
  uint32_t surface;      // buttons
  uint32_t primary;      // accents, active elements
  uint32_t text;
  uint32_t textMuted;
  uint32_t radarGrid;
  uint32_t aircraft;
  uint32_t favorite;
  uint32_t rescue;       // fire brigade and other rescue vehicles
  uint32_t runway, taxiway, terminal, building, gate, taxiName;
  uint32_t land, water, river, border, city;  // land and water: the two sides of a shore
  uint32_t alert;        // emergencies
  bool mcdu = false;     // settings as pages of an MCDU, see ui/mcdu.hpp
};

namespace theme {

void begin(lv_display_t* display, int index);
int count();
const Theme& get(int index);
int currentIndex();
const Theme& current();
// The user's choice, or the color of the theme.
uint32_t aircraftColor();
uint32_t ringColor();
// Restyles everything that is on screen.
void select(int index);

}  // namespace theme
