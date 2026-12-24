// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// Finds out what runs while the free memory is low (debug build only). A timer
// looks every millisecond; each dip below a limit becomes one entry.
#pragma once

#include <Arduino.h>

namespace memory_watch {

enum Slot { Net, Ui, kSlots };

#if CYD_DEBUG

struct Dip {
  uint32_t atMs, lengthMs, free, largest;
  const char* doing[kSlots];
  int screens;
};

void begin();
void mark(Slot slot, const char* doing);
void screens(int change);     // one more or one less exists
void setLimit(uint32_t free);  // also clears the list
void print();

#else

inline void begin() {}
inline void mark(Slot, const char*) {}
inline void screens(int) {}

#endif

// Marks until the end of the block, then returns to the previous text.
class During {
 public:
  During(Slot slot, const char* doing) : slot_(slot) { mark(slot, doing); }
  ~During() { mark(slot_, "-"); }

 private:
  const Slot slot_;
};

}  // namespace memory_watch
