// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// The first start: logo, WiFi, files for the SD card, the place, a word about trying things out.
// Every step can be skipped. Shown until a network is stored and the last page was reached.
#pragma once

#include <lvgl.h>

namespace first_setup {

bool needed();
void start();  // over the radar
void build(lv_obj_t* screen);
void networkFound();  // the list of networks calls this when the connection is there

#if CYD_DEBUG
void test(int step);  // opens one page, -1 (logo) to 3; nothing is stored in the test mode
#endif

}  // namespace first_setup
