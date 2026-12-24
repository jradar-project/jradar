// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
#include "ui/text_input.hpp"

#include "ui/text.hpp"
#include "ui/theme.hpp"
#include "ui/ui.hpp"

namespace ui {
namespace {

using Ctrl = lv_buttonmatrix_ctrl_t;
constexpr Ctrl key(int width) { return Ctrl(width | LV_BUTTONMATRIX_CTRL_POPOVER); }
constexpr Ctrl special(int width) {
  return Ctrl(width | LV_BUTTONMATRIX_CTRL_CHECKED | LV_BUTTONMATRIX_CTRL_NO_REPEAT);
}
constexpr Ctrl erase(int width) { return Ctrl(width | LV_BUTTONMATRIX_CTRL_CHECKED); }

// "abc", "ABC" and "1#" are recognized by LVGL and switch the layout.
const char* const kLower[] = {
    "q", "w", "e", "r", "t", "z", "u", "i", "o", "p", "\n",
    "a", "s", "d", "f", "g", "h", "j", "k", "l", "\n",
    "ABC", "y", "x", "c", "v", "b", "n", "m", LV_SYMBOL_BACKSPACE, "\n",
    "1#", ",", " ", ".", LV_SYMBOL_OK, ""};
const char* const kUpper[] = {
    "Q", "W", "E", "R", "T", "Z", "U", "I", "O", "P", "\n",
    "A", "S", "D", "F", "G", "H", "J", "K", "L", "\n",
    "abc", "Y", "X", "C", "V", "B", "N", "M", LV_SYMBOL_BACKSPACE, "\n",
    "1#", ",", " ", ".", LV_SYMBOL_OK, ""};
const Ctrl kLetterCtrl[] = {
    key(2), key(2), key(2), key(2), key(2), key(2), key(2), key(2), key(2), key(2),
    key(2), key(2), key(2), key(2), key(2), key(2), key(2), key(2), key(2),
    special(3), key(2), key(2), key(2), key(2), key(2), key(2), key(2), erase(3),
    special(3), key(2), key(8), key(2), special(4)};

// Together with "," and "." every printable ASCII character is available.
const char* const kSymbols[] = {
    "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n",
    "!", "\"", "#", "$", "%", "&", "'", "(", ")", "*", "\n",
    "+", "-", "/", ":", ";", "<", "=", ">", "?", "@", "\n",
    "[", "\\", "]", "^", "_", "`", "{", "|", "}", "~", "\n",
    "abc", " ", LV_SYMBOL_BACKSPACE, LV_SYMBOL_OK, ""};
const Ctrl kSymbolCtrl[] = {
    key(2), key(2), key(2), key(2), key(2), key(2), key(2), key(2), key(2), key(2),
    key(2), key(2), key(2), key(2), key(2), key(2), key(2), key(2), key(2), key(2),
    key(2), key(2), key(2), key(2), key(2), key(2), key(2), key(2), key(2), key(2),
    key(2), key(2), key(2), key(2), key(2), key(2), key(2), key(2), key(2), key(2),
    special(3), key(8), erase(3), special(4)};

const char* const kPad[] = {"1", "2", "3", "N", "S", "\n",
                             "4", "5", "6", "E", "W", "\n",
                             "7", "8", "9", ".", LV_SYMBOL_BACKSPACE, "\n",
                             "0", "-", "/", LV_SYMBOL_OK, ""};
const Ctrl kPadCtrl[] = {key(1), key(1), key(1), special(1), special(1),
                         key(1), key(1), key(1), special(1), special(1),
                         key(1), key(1), key(1), key(1), erase(1),
                         key(1), key(1), key(1), special(2)};

// Both can be exchanged, with a key at the same place. LVGL knows "ABC", the
// other one has a compass rose, see onPlaceKey(). The search takes hyphen and slash
// as a space, so there are no keys for them.
constexpr const char* kCompass = "  ";  // drawn by drawCompass()
const char* const kPlacePad[] = {"1", "2", "3", "N", "S", "\n",
                                 "4", "5", "6", "E", "W", "\n",
                                 "7", "8", "9", ".", LV_SYMBOL_BACKSPACE, "\n",
                                 "0", "-", "/", "ABC", LV_SYMBOL_OK, ""};
const Ctrl kPlacePadCtrl[] = {key(1), key(1), key(1), special(1), special(1),
                              key(1), key(1), key(1), special(1), special(1),
                              key(1), key(1), key(1), key(1), erase(1),
                              key(1), key(1), key(1), special(1), special(1)};
const char* const kPlaceLetters[] = {
    "Q", "W", "E", "R", "T", "Z", "U", "I", "O", "P", "\n",
    "A", "S", "D", "F", "G", "H", "J", "K", "L", "\n",
    "Y", "X", "C", "V", "B", "N", "M", LV_SYMBOL_BACKSPACE, "\n",
    " ", kCompass, LV_SYMBOL_OK, ""};
const Ctrl kPlaceLettersCtrl[] = {
    key(2), key(2), key(2), key(2), key(2), key(2), key(2), key(2), key(2), key(2),
    key(2), key(2), key(2), key(2), key(2), key(2), key(2), key(2), key(2),
    key(2), key(2), key(2), key(2), key(2), key(2), key(2), erase(4),
    key(12), special(4), special(4)};

const char* const kNumber[] = {"1", "2", "3", LV_SYMBOL_BACKSPACE, "\n",
                               "4", "5", "6", ".", "\n",
                               "7", "8", "9", "0", "\n",
                               LV_SYMBOL_OK, ""};
const Ctrl kNumberCtrl[] = {key(1), key(1), key(1), erase(1), key(1), key(1), key(1), key(1),
                            key(1), key(1), key(1), key(1), special(1)};

const char* const kWholeNumber[] = {"1", "2", "3", "\n",
                                    "4", "5", "6", "\n",
                                    "7", "8", "9", "\n",
                                    LV_SYMBOL_BACKSPACE, "0", LV_SYMBOL_OK, ""};
const Ctrl kWholeNumberCtrl[] = {key(1), key(1), key(1), key(1), key(1), key(1), key(1), key(1), key(1),
                                 erase(1), key(1), special(1)};

TextRequest request;
lv_obj_t* helpButton = nullptr;
bool onPad = false;  // are coordinates typed at the moment?
lv_obj_t* titleLabel = nullptr;
lv_obj_t* field = nullptr;

void showPreview() {
  if (!request.preview || (request.places && !onPad)) return;
  const String s = request.preview(lv_textarea_get_text(field));
  lv_label_set_text(titleLabel, s.isEmpty() ? request.title : s.c_str());
}

constexpr int kHits = 2;
constexpr uint32_t kPauseMs = 250;
lv_obj_t* hits[kHits];
bool searchDue = false;
uint32_t lastKeyMs = 0;

void onTextChanged(lv_event_t*) {
  if (onPad) return;
  searchDue = true;
  lastKeyMs = millis();
}

void showHits() {
  if (!searchDue || millis() - lastKeyMs < kPauseMs) return;
  searchDue = false;
  const auto found = request.suggest(lv_textarea_get_text(field));
  for (size_t i = 0; i < kHits; ++i) {
    lv_obj_set_hidden(hits[i], i >= found.size());
    if (i < found.size()) lv_label_set_text(lv_obj_get_child(hits[i], 0), found[i].c_str());
  }
  lv_obj_set_hidden(titleLabel, !found.empty());
  lv_label_set_text(titleLabel, strlen(lv_textarea_get_text(field)) < 2 ? request.title : text::kNoPlace);
}

// The other keyboard: what was typed makes no sense there.
void showKind(bool pad) {
  // The finger is now on a key of the new layout: it must not count, too.
  if (lv_indev_t* touch = lv_indev_active()) lv_indev_wait_release(touch);
  onPad = pad;
  searchDue = false;
  lv_textarea_set_text(field, "");
  searchDue = false;
  for (auto* h : hits) lv_obj_set_hidden(h, true);
  lv_obj_set_hidden(helpButton, !pad);
  lv_obj_set_hidden(titleLabel, false);
  lv_label_set_text(titleLabel, pad ? text::kCoordHelpTitle : request.title);
}

void onPlaceKey(lv_event_t* e) {
  lv_obj_t* kb = lv_event_get_current_target_obj(e);
  const char* key = lv_buttonmatrix_get_button_text(kb, lv_buttonmatrix_get_selected_button(kb));
  if (key && !strcmp(key, kCompass)) {
    lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_SPECIAL);
  } else {
    lv_keyboard_def_event_cb(e);
  }
  const bool pad = lv_keyboard_get_mode(kb) == LV_KEYBOARD_MODE_SPECIAL;
  if (pad != onPad) showKind(pad);
}

// On the key that leads to the coordinates: N at the top right, then clockwise.
void drawCompass(lv_event_t* e) {
  if (onPad) return;
  lv_area_t area;
  lv_obj_get_coords(lv_event_get_current_target_obj(e), &area);
  lv_layer_t* layer = lv_event_get_layer(e);
  const lv_color_t color = lv_color_hex(theme::current().text);
  const int x = area.x1 + 223, y = area.y2 - 19;  // middle of the key
  constexpr int kLong = 16, kWide = 4;
  static constexpr int8_t kPoints[4][2] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}};
  for (const auto& p : kPoints) {
    for (int side : {1, -1}) {  // half of each point is light, the other half dark
      lv_draw_triangle_dsc_t d;
      lv_draw_triangle_dsc_init(&d);
      d.color = color;
      d.opa = side > 0 ? LV_OPA_COVER : LV_OPA_40;
      d.p[0] = {x, y};
      d.p[1] = {x + p[0] * kLong, y + p[1] * kLong};
      d.p[2] = {x + (p[0] - p[1] * side) * kWide, y + (p[1] + p[0] * side) * kWide};
      lv_draw_triangle(layer, &d);
    }
  }
  static constexpr struct { const char* text; int8_t x, y; } kLetters[] = {
      {"N", 12, -11}, {"E", 12, 11}, {"S", -12, 11}, {"W", -12, -11}};
  for (const auto& l : kLetters) {
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.font = &lv_font_montserrat_12;
    d.color = color;
    d.text = l.text;
    d.align = LV_TEXT_ALIGN_CENTER;
    const lv_area_t at = {x + l.x - 8, y + l.y - 7, x + l.x + 8, y + l.y + 7};
    lv_draw_label(layer, &d, &at);
  }
}

void addHits(lv_obj_t* screen) {
  constexpr int kLeft = 60, kWidth = (kScreenW - kLeft - 3) / kHits;
  for (int i = 0; i < kHits; ++i) {
    hits[i] = addButton(screen, "", [](lv_event_t* e) {
      const auto pick = std::move(request.onSuggestion);
      if (pick) pick(size_t(lv_event_get_user_data(e)));
    }, reinterpret_cast<void*>(intptr_t(i)));
    lv_obj_set_size(hits[i], kWidth, kHeaderHeight);
    lv_obj_align(hits[i], LV_ALIGN_TOP_LEFT, kLeft + i * (kWidth + 3), 0);
    lv_obj_set_style_pad_hor(hits[i], 5, 0);
    lv_obj_t* label = lv_obj_get_child(hits[i], 0);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_12, 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_CLIP);
    lv_obj_set_size(label, kWidth - 10, 30);
    lv_obj_set_hidden(hits[i], true);
  }
  lv_obj_add_event_cb(field, onTextChanged, LV_EVENT_VALUE_CHANGED, nullptr);
  searchDue = false;
  addTimer(screen, showHits, 50);
}

// Covers the screen; the text typed so far stays as it is.
void showHelp(lv_event_t* e) {
  lv_obj_t* screen = lv_obj_get_screen(lv_event_get_current_target_obj(e));
  lv_obj_t* box = lv_obj_create(screen);
  lv_obj_set_size(box, kScreenW, kScreenH);
  lv_obj_set_style_radius(box, 0, 0);
  lv_obj_set_style_border_width(box, 0, 0);
  lv_obj_set_style_pad_all(box, 0, 0);
  lv_obj_set_style_bg_color(box, lv_color_hex(theme::current().background), 0);
  lv_obj_set_style_text_color(box, lv_color_hex(theme::current().text), 0);
  lv_obj_set_scrollable(box, false);

  auto add = [box](const char* s, int x, int y, int width, bool muted) {
    lv_obj_t* label = lv_label_create(box);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_14, 0);
    if (muted) lv_obj_set_style_text_color(label, lv_color_hex(theme::current().textMuted), 0);
    lv_obj_set_width(label, width);
    lv_label_set_text(label, s);
    lv_obj_set_pos(label, x, y);
    return label;
  };
  lv_obj_set_style_text_font(add(text::kCoordHelpTitle, 12, 11, 220, false),
                             LV_FONT_DEFAULT, 0);
  add(text::kCoordHelpIntro, 12, 52, kScreenW - 24, false);
  int y = 80;
  for (const auto* row = text::kCoordHelp; row->example; ++row, y += 25) {
    add(row->example, 12, y, 150, false);
    add(row->meaning, 168, y, kScreenW - 172, true);
  }
  add(text::kCoordHelpNote, 12, y + 8, kScreenW - 24, false);

  lv_obj_t* close = addButton(box, LV_SYMBOL_CLOSE, [](lv_event_t* ev) {
    lv_obj_delete_async(lv_obj_get_parent(lv_event_get_current_target_obj(ev)));
  });
  lv_obj_set_size(close, 56, kHeaderHeight);
  lv_obj_align(close, LV_ALIGN_TOP_RIGHT, 0, 0);
}

void onReady(lv_event_t*) {
  const String value = lv_textarea_get_text(field);
  if (int(value.length()) < request.minLength) {
    lv_label_set_text_fmt(titleLabel, text::kTooShort, request.minLength);
    return;
  }
  const char* error = request.check ? request.check(value) : nullptr;
  if (error) {
    lv_label_set_text(titleLabel, error);
    return;
  }
  const auto done = std::move(request.onDone);
  back();
  if (done) done(value);
}

// The icon shows what a tap does: hide or show the password.
void onEye(lv_event_t* e) {
  const bool hide = !lv_textarea_get_password_mode(field);
  lv_textarea_set_password_mode(field, hide);
  lv_obj_t* label = lv_obj_get_child(lv_event_get_current_target_obj(e), 0);
  lv_label_set_text(label, hide ? LV_SYMBOL_EYE_OPEN : LV_SYMBOL_EYE_CLOSE);
}

void build(lv_obj_t* screen) {
  onPad = request.coordinates;
  titleLabel = addHeader(screen, request.title);
  field = lv_textarea_create(screen);
  lv_textarea_set_one_line(field, true);
  lv_textarea_set_max_length(field, request.maxLength);
  lv_textarea_set_text(field, request.initial.c_str());
  lv_obj_set_size(field, kScreenW - 4, 36);
  lv_obj_set_style_pad_ver(field, 7, 0);
  lv_obj_align(field, LV_ALIGN_TOP_MID, 0, kHeaderHeight + 2);
  lv_obj_add_state(field, LV_STATE_FOCUSED);  // shows the cursor
  if (request.preview) {
    lv_obj_set_style_text_font(titleLabel, &lv_font_montserrat_14, 0);
    lv_obj_align(titleLabel, LV_ALIGN_TOP_LEFT, 66, 12);
    lv_obj_add_event_cb(
        field, [](lv_event_t*) { showPreview(); }, LV_EVENT_VALUE_CHANGED, nullptr);
    showPreview();
  }
  if (request.coordinates || request.clearButton) {
    lv_obj_set_width(field, kScreenW - 52);
    lv_obj_align(field, LV_ALIGN_TOP_LEFT, 2, kHeaderHeight + 2);
    lv_obj_t* clear = addButton(screen, LV_SYMBOL_CLOSE,
                                [](lv_event_t*) {
                                  lv_textarea_set_text(field, "");
                                  showPreview();
                                });
    lv_obj_set_size(clear, 46, 36);
    lv_obj_align(clear, LV_ALIGN_TOP_RIGHT, -1, kHeaderHeight + 2);
  }
  if (request.coordinates || request.places) {
    helpButton = addButton(screen, "?", showHelp);
    lv_obj_set_size(helpButton, 56, kHeaderHeight);
    lv_obj_align(helpButton, LV_ALIGN_TOP_RIGHT, 0, 0);
    lv_obj_set_hidden(helpButton, !request.coordinates);
  }
  if (request.places) addHits(screen);
  if (request.password) {
    // Readable at first: typing on this small keyboard is error-prone.
    lv_textarea_set_password_show_time(field, 700);
    lv_obj_t* eye = addButton(screen, LV_SYMBOL_EYE_CLOSE, onEye);
    lv_obj_set_size(eye, 56, kHeaderHeight);
    lv_obj_align(eye, LV_ALIGN_TOP_RIGHT, 0, 0);
    setTouchLogging(false);
    lv_obj_add_event_cb(
        screen, [](lv_event_t*) { setTouchLogging(true); }, LV_EVENT_DELETE, nullptr);
  }

  lv_obj_t* kb = lv_keyboard_create(screen);
  lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_TEXT_LOWER, kLower, kLetterCtrl);
  lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_TEXT_UPPER, kUpper, kLetterCtrl);
  lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_SPECIAL, kSymbols, kSymbolCtrl);
  lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_NUMBER, kPad, kPadCtrl);
  if (request.places) {
    lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_TEXT_UPPER, kPlaceLetters, kPlaceLettersCtrl);
    lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_SPECIAL, kPlacePad, kPlacePadCtrl);
    lv_obj_remove_event_cb(kb, lv_keyboard_def_event_cb);
    lv_obj_add_event_cb(kb, onPlaceKey, LV_EVENT_VALUE_CHANGED, nullptr);
    lv_obj_add_event_cb(kb, drawCompass, LV_EVENT_DRAW_MAIN_END, nullptr);
  }
  lv_keyboard_set_mode(kb, request.places && request.coordinates ? LV_KEYBOARD_MODE_SPECIAL
                           : request.coordinates ? LV_KEYBOARD_MODE_NUMBER
                           : request.upperCase ? LV_KEYBOARD_MODE_TEXT_UPPER
                                               : LV_KEYBOARD_MODE_TEXT_LOWER);
  if (request.number || request.wholeNumber) {
    if (request.wholeNumber) lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_USER_1, kWholeNumber, kWholeNumberCtrl);
    else lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_USER_1, kNumber, kNumberCtrl);
    lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_USER_1);
  }
  lv_keyboard_set_popovers(kb, true);
  lv_keyboard_set_textarea(kb, field);
  lv_obj_set_size(kb, kScreenW, 160);
  lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_set_style_pad_all(kb, 1, 0);
  lv_obj_set_style_pad_gap(kb, 2, 0);
  lv_obj_add_event_cb(kb, onReady, LV_EVENT_READY, nullptr);
}

}  // namespace

void askText(TextRequest r) {
  request = std::move(r);
  open(build);
}

}  // namespace ui
