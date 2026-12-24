// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
#include "ui/theme.hpp"

#include "settings.hpp"
#include "ui/palette.hpp"

namespace theme {
namespace {

const Theme kBuiltIn[] = {
    {"Night", true, 0x000000, 0x1B2430, 0x2E9E5B, 0xE8F0F2, 0x8FA3AD, 0x1F5F3A, 0xFFD23F, 0xFF7AD9, 0xFF8C1A,
     0xAEB8BE, 0x2C6E49, 0x9C7432, 0x4C545C, 0x5D86C4, 0x5FA87E, 0xB57B32, 0x1E4C86, 0x234E80, 0x77808A, 0xA89A78, 0xE5392F},
    {"Day", false, 0xF2F5F7, 0xD5DEE5, 0x1769AA, 0x101820, 0x52616B, 0x8FB3C9, 0x8A4B00, 0x9C1FA0, 0xD96A00,
     0x37424A, 0x5E9E78, 0xB07A1E, 0xA9B2BA, 0x3F6FB5, 0x2F7A4E, 0xCDA062, 0x7DB2E8, 0x86B4E0, 0x7D868E, 0x7A6A45, 0xC5221F},
    {"MCDU", true, 0x000000, 0x2C3036, 0x1292AE, 0xE8E8E8, 0x9AA6B0, 0x66707A, 0xFFFFFF, 0xFF7AD9, 0xFFAA28,
     0xAEB8BE, 0x2C6E49, 0x9C7432, 0x4C545C, 0x5D86C4, 0x5FA87E, 0xB57B32, 0x1E4C86, 0x234E80, 0x77808A, 0xA89A78, 0xE5392F, true},
};
constexpr int kCount = sizeof(kBuiltIn) / sizeof(kBuiltIn[0]);

lv_display_t* display = nullptr;
lv_theme_t* uiTheme = nullptr;
int selected = 0;
lv_style_t screenStyle, surfaceStyle, pressedStyle;

// Runs for every new object, after the LVGL default theme.
void applyColors(lv_theme_t*, lv_obj_t* obj) {
  if (lv_obj_get_parent(obj) == nullptr) {
    lv_obj_add_style(obj, &screenStyle, LV_PART_MAIN);
  } else if (lv_obj_check_type(obj, &lv_button_class)) {
    lv_obj_add_style(obj, &surfaceStyle, LV_PART_MAIN);
    lv_obj_add_style(obj, &pressedStyle, LV_STATE_PRESSED);
  }
}

void updateStyles() {
  const Theme& t = current();
  lv_style_set_bg_color(&screenStyle, lv_color_hex(t.background));
  lv_style_set_text_color(&screenStyle, lv_color_hex(t.text));
  lv_style_set_bg_color(&surfaceStyle, lv_color_hex(t.surface));
  lv_style_set_text_color(&surfaceStyle, lv_color_hex(t.text));
  lv_style_set_shadow_width(&surfaceStyle, 0);
  lv_style_set_bg_color(&pressedStyle, lv_color_hex(t.primary));
  lv_theme_set_parent(uiTheme,
                      lv_theme_default_init(display, lv_color_hex(t.primary),
                                            lv_color_hex(t.aircraft), t.dark,
                                            LV_FONT_DEFAULT));
  lv_display_set_theme(display, uiTheme);
}

}  // namespace

void begin(lv_display_t* d, int index) {
  display = d;
  if (index >= 0 && index < kCount) selected = index;
  lv_style_init(&screenStyle);
  lv_style_init(&surfaceStyle);
  lv_style_init(&pressedStyle);
  uiTheme = lv_theme_create();
  lv_theme_set_apply_cb(uiTheme, applyColors);
  updateStyles();
}

int count() { return kCount; }
const Theme& get(int index) { return kBuiltIn[index]; }
int currentIndex() { return selected; }
const Theme& current() { return kBuiltIn[selected]; }

uint32_t aircraftColor() {
  const int choice = settings::aircraftColor();
  if (choice <= 0 || !palette::valid(choice)) return current().aircraft;
  return palette::color(choice, current().dark);
}
uint32_t ringColor() {
  const int choice = settings::ringColor();
  if (choice <= 0 || !palette::valid(choice)) return current().radarGrid;
  return palette::ring(choice, current().dark, current().background);
}

void select(int index) {
  if (index < 0 || index >= kCount || index == selected) return;
  selected = index;
  updateStyles();
  lv_obj_report_style_change(nullptr);
}

}  // namespace theme
