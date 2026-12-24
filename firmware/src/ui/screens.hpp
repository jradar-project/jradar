// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
#pragma once

#include <lvgl.h>

#include "net/wifi_manager.hpp"
#include "settings.hpp"
#include "web/web_server.hpp"

namespace screens {

void begin(WifiManager& wifi, WebInterface& web);  // before the first screen is opened

void settings(lv_obj_t* screen);
void themes(lv_obj_t* screen);
void openColors(bool rings);  // colors of the range rings or of the aircraft
void wifi(lv_obj_t* screen);
void altitude(lv_obj_t* screen);
void about(lv_obj_t* screen);
void sdCard(lv_obj_t* screen);
void readCard();  // again, for example after one was inserted
void factoryReset(lv_obj_t* screen);
void openAltitudeTable(bool upper);  // all levels for one limit
void webAccess(lv_obj_t* screen);
void favoriteList(lv_obj_t* screen);
// Asks whether to store the flight or the aircraft; opens the entry if known.
void saveAircraft(const Aircraft& a);

// Shows a change made in the browser at once, but does not disturb typing.
void refreshAfterChange();

// Shared building blocks: scrollable list below the header and its entries.
lv_obj_t* addList(lv_obj_t* screen);
lv_obj_t* addEntry(lv_obj_t* list, const char* icon, const char* text, lv_event_cb_t onClick,
                   void* userData = nullptr);
// Key at the top right of a table of values: any other value can be typed. "read"
// returns false if the text is not valid; after "use" the table is left.
using ReadNumber = bool (*)(const char* text, double& value);
using UseNumber = void (*)(double value);
void addNumberKey(lv_obj_t* screen, const char* hint, ReadNumber read, UseNumber use, bool whole = true,
                  int digits = 5);
void formatFl(char* out, size_t size, int fl);
void formatRange(char* out, size_t size, float nm);  // "0.5 NM", "50 NM"
void formatBand(char* out, size_t size, const settings::Radar& r);  // "Altitude: ..."

}  // namespace screens
