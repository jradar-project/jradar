// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// The SD card with the tables (docs/CARD_FORMAT.md). Only reading, and only from the
// main loop; for writing see sd_writer.hpp. Without a card everything else works.
#pragma once

#include <functional>

#include "card/source.hpp"

namespace sd_card {

enum class State : uint8_t { None, WrongFormat, Ready, Lost };  // Lost: pulled out, or an error

// Names of airlines and details of aircraft exist as files, too, but nothing uses them yet.
enum File : uint8_t { Airports, Cities, Map, Layout, Routes, kFiles };

// Looks for a card and its files. Again after a card was inserted: takes up to
// some seconds.
void begin();
State state();
uint32_t sizeMb();
uint8_t drive();  // number for the driver, only valid if Ready

bool has(File f);        // present and of the right kind
uint32_t date(File f);   // YYYYMMDD
const char* fileName(File f);
card::Source& file(File f);

#if CYD_DEBUG
void pretend(State s);  // as if there were no usable card or an empty one, until begin()
void speedTest();
bool readTest(const char* name, const std::function<bool(card::Source&)>& use);  // any file of the main folder
void checkFiles();  // compares the checksums, takes minutes
#endif

}  // namespace sd_card
