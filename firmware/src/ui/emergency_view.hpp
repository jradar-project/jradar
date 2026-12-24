// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// Alerts for aircraft with an emergency squawk near the regular center.
#pragma once

#include <lvgl.h>

#include "radar/client.hpp"

namespace emergency_view {

void begin(AdsbClient& client);
void applySettings();         // switches the watch on or off

struct Count {
  int all = 0;     // active within the chosen distance
  int unseen = 0;  // of these: not opened yet, whatever the reason: just begun, flown in, distance changed
};
Count count();                // call regularly, it also remembers what is still active
void open();                  // info screen, or a list if there are several
void openList();              // at any time, also if there are none

struct Brief {  // for the web page
  int code = 0, nm = 0;
  char name[12] = "", type[8] = "", hex[8] = "";
};
std::vector<Brief> briefs();
bool followOnMap(const char* hex);  // false: not active any more

void settings(lv_obj_t* screen);
void formatSetting(char* out, size_t size);

}  // namespace emergency_view
