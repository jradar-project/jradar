// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// The settings as pages of an Airbus MCDU, used by the theme "MCDU": line select
// keys on the left, scratchpad at the bottom, keypad in a second screen.
#pragma once

#include <lvgl.h>

#include "net/wifi_manager.hpp"
#include "web/web_server.hpp"

namespace mcdu {

void begin(WifiManager& wifi, WebInterface& web);
void page(lv_obj_t* screen);

}  // namespace mcdu
