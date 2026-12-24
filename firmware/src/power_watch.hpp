// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// Notices a power supply that is too weak. A drop of the voltage is reported by the
// chip; if the voltage is gone completely, it looks like switching on. So several starts in
// a row that did not last a minute count, too.
#pragma once

namespace power_watch {

void begin();  // before the WiFi starts, which needs the most current
void poll();   // in the main loop
bool weak();
void dismiss();  // the user has seen it; also when a PC is connected
#if CYD_DEBUG
void test();  // as if it had happened
#endif

}  // namespace power_watch
