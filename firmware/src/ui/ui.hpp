// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// LVGL setup and screen navigation.
#pragma once

#include <lvgl.h>

#include "board/display.hpp"
#include "input/input.hpp"

namespace ui {

// Fills an empty screen. Screens are rebuilt when shown and deleted when left,
// so only the visible one uses memory.
using ScreenBuilder = void (*)(lv_obj_t* screen);

bool begin(Display& display, Input& input);
void poll();                          // call in the main loop, builds a new screen
void open(ScreenBuilder builder);     // go one level deeper
bool showing(ScreenBuilder builder);  // is this the current screen?
void home();                          // return to the first screen, the radar
void back();                          // return to the previous screen
void backTo(ScreenBuilder builder);   // return to this one, or stay and build it again
void setTouchLogging(bool on);        // off while a password is typed
void serviceTouch();                  // call during long calculations
void rebuild();                       // build the current screen again

// Calls "tick" regularly as long as the screen exists.
void addTimer(lv_obj_t* screen, void (*tick)(), uint32_t periodMs);

// Building blocks. Touch areas are at least 40 px high.
constexpr int kHeaderHeight = 40;
lv_obj_t* addHeader(lv_obj_t* screen, const char* title);  // with back button
lv_obj_t* addButton(lv_obj_t* parent, const char* text, lv_event_cb_t onClick,
                    void* userData = nullptr);

}  // namespace ui
