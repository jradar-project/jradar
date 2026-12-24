// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// Full screen text entry with on-screen keyboard.
#pragma once

#include <Arduino.h>

#include <functional>
#include <string>
#include <vector>

namespace ui {

struct TextRequest {
  const char* title = "";
  String initial;
  int minLength = 0;
  int maxLength = 64;
  bool password = false;
  bool clearButton = false;
  bool upperCase = false;    // start with capital letters
  bool coordinates = false;  // number pad with N, S, E, W
  bool number = false;       // digits and point only
  bool wholeNumber = false;  // digits only
  // Names of places: only capital letters, "suggest" is needed. A key changes between
  // this and the number pad; "coordinates" says which one comes first.
  bool places = false;
  // Text for the title line after every change, optional.
  std::function<String(const String&)> preview;
  // Returns an error text, or nullptr if the input is fine.
  std::function<const char*(const String&)> check;
  // Hits for the text so far, "title\ndetail" each. The first two appear as buttons
  // instead of the title, a moment after the last key.
  std::function<std::vector<std::string>(const String&)> suggest;
  std::function<void(size_t)> onSuggestion;   // has to leave the screen
  std::function<void(const String&)> onDone;  // called after closing with OK
};

void askText(TextRequest request);

}  // namespace ui
