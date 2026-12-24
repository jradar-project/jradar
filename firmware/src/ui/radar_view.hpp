// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// The radar screen.
#pragma once

#include <lvgl.h>

#include "net/wifi_manager.hpp"
#include "radar/client.hpp"

namespace radar_view {

void begin(AdsbClient& client, WifiManager& wifi);
void build(lv_obj_t* screen);
void legend(lv_obj_t* screen);      // explains symbols and colors
void help(lv_obj_t* screen);    // how to use the device, leads to the legend
void powerInfo(lv_obj_t* screen);
lv_obj_t* addPreview(lv_obj_t* parent);  // small radar in the chosen colors
// Speed, altitude and track of the followed aircraft, one after the other.
void formatFollowed(char* out, size_t size, const char* separator);
void rangeTable(lv_obj_t* screen);  // all ranges to choose from

#if CYD_DEBUG
void dump();  // positions of the aircraft on the screen
extern bool symbolTest;  // draw all symbols instead of the radar
extern uint32_t layoutMicros;  // time of the last label layout
#endif

}  // namespace radar_view
