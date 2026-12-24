// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// Looks for a new version and loads it to the SD card (docs/UPDATES.md). Works in the network task,
// in pieces between the requests for the radar. Functions may be called from every task.
#pragma once

#include <cstdint>
#include <vector>

#include "update/release.hpp"

namespace updater {

enum class State : uint8_t {
  Idle,
  Checking,
  UpToDate,
  Available,  // there is something new
  Loading,
  Ready,   // everything is on the card and checked: can be installed
  Installing,  // restarts at the end
  Failed   // see "problem"; what was loaded so far is kept
};

struct Status {
  State state = State::Idle;
  int version = 0;
  std::string name;
  uint32_t doneKb = 0, totalKb = 0;  // only what is missing on the card
  bool filling = false;  // only the card files of the running version
  const char* problem = "";
};

bool configured();  // is there an address?
void check();
// The card files of the running version, for a new or empty card. "loadThem": without another question.
// Returns false if something else is being done.
bool checkOwn(bool loadThem = false);
void load();    // after a check that found something, continues a broken download
void install();  // if ready
void cancel();  // checking or loading
Status status();
std::vector<update::Change> changes();  // newer than the running version

// In the main loop: looks for a new version once a day, reads the card again after it was filled.
void poll(bool online);
// Is there something the user should know? Not if this version is to be skipped, or for a day after later().
bool notice();
void later();
void skip();
// Seconds since the last answer, -1: none since the start.
int32_t checkedAgo();
bool cardIncomplete();  // files of the running version are missing and can be loaded

// After the start of a new version: it is kept only if it has proved itself, otherwise the next start
// brings the old one back. Call in the main loop; "works": the radar has received data.
void confirm(bool works);
bool wentBack();  // the newest version did not start properly, this is the old one again

// For the network task.
bool hasWork();
void work();  // some seconds

#if CYD_DEBUG
bool command(const char* s);  // "check", "load", "cancel", "status", "tunnel": see firmware/test/update_server.py
#endif

}  // namespace updater
