// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
#include "ui/ui.hpp"

#include "memory_watch.hpp"
#include "settings.hpp"
#include "ui/theme.hpp"

namespace ui {
namespace {

constexpr int kBufferLines = 24;
constexpr int kMaxDepth = 6;

Display* lcd = nullptr;
Input* touch = nullptr;
ScreenBuilder stack[kMaxDepth];
int depth = 0;
lv_obj_t* blank = nullptr;  // shown for a moment while the screens change
bool changed = false;

void flush(lv_display_t* d, const lv_area_t* a, uint8_t* pixels) {
  lcd->pushImage(a->x1, a->y1, lv_area_get_width(a), lv_area_get_height(a),
                 reinterpret_cast<const lgfx::swap565_t*>(pixels));
  touch->service();
  lv_display_flush_ready(d);
}

void readPointer(lv_indev_t*, lv_indev_data_t* data) {
  touch->service();
  Pointer p;
  data->continue_reading = touch->next(p);
  data->point.x = p.x;
  data->point.y = p.y;
  data->state = p.down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

// Not at once: this runs in an event of the old screen, which has to be deleted
// before the new one is built. Both together would need 10 KB more.
void show() { changed = true; }

void buildScreen() {
  memory_watch::During building(memory_watch::Ui, "build");
  lv_obj_t* old = lv_screen_active();
  if (old != blank) {
    lv_screen_load(blank);
    lv_obj_delete(old);
  }
  memory_watch::screens(1);
  lv_obj_t* screen = lv_obj_create(nullptr);
  lv_obj_set_scrollable(screen, false);
  lv_obj_add_event_cb(screen, [](lv_event_t*) { memory_watch::screens(-1); }, LV_EVENT_DELETE,
                      nullptr);
  stack[depth - 1](screen);
  lv_screen_load(screen);
}

}  // namespace

bool begin(Display& display, Input& input) {
  lcd = &display;
  touch = &input;
  lv_init();
  lv_tick_set_cb([]() -> uint32_t { return millis(); });

  constexpr size_t size = kScreenW * kBufferLines * 2;
  void* buffer = heap_caps_malloc(size, MALLOC_CAP_DMA);
  if (!buffer) return false;
  lv_display_t* d = lv_display_create(kScreenW, kScreenH);
  lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565_SWAPPED);
  lv_display_set_buffers(d, buffer, nullptr, size, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(d, flush);
  theme::begin(d, settings::themeIndex());
  blank = lv_obj_create(nullptr);

  lv_indev_t* pointer = lv_indev_create();
  lv_indev_set_type(pointer, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(pointer, readPointer);
  lv_timer_set_period(lv_indev_get_read_timer(pointer), Input::kPollMs);
  return true;
}

void open(ScreenBuilder builder) {
  if (depth >= kMaxDepth) return;
  stack[depth++] = builder;
  show();
}

bool showing(ScreenBuilder builder) { return depth > 0 && stack[depth - 1] == builder; }

void poll() {
  if (!changed) return;
  changed = false;
  buildScreen();
}

void home() {
  depth = 1;
  show();
}

void back() {
  if (depth <= 1) return;
  --depth;
  show();
}

void backTo(ScreenBuilder builder) {
  for (int d = depth; d > 0; --d) {
    if (stack[d - 1] != builder) continue;
    depth = d;
    show();
    return;
  }
}

void setTouchLogging(bool on) { touch->setLogging(on); }

void serviceTouch() { touch->service(); }

void rebuild() {
  if (depth > 0) show();
}

void addTimer(lv_obj_t* screen, void (*tick)(), uint32_t periodMs) {
  lv_timer_t* timer = lv_timer_create(
      [](lv_timer_t* t) { reinterpret_cast<void (*)()>(lv_timer_get_user_data(t))(); }, periodMs,
      reinterpret_cast<void*>(tick));
  lv_obj_add_event_cb(
      screen,
      [](lv_event_t* e) {
        lv_timer_delete(static_cast<lv_timer_t*>(lv_event_get_user_data(e)));
      },
      LV_EVENT_DELETE, timer);
}

lv_obj_t* addButton(lv_obj_t* parent, const char* text, lv_event_cb_t onClick, void* userData) {
  lv_obj_t* b = lv_button_create(parent);
  lv_obj_set_height(b, 40);
  lv_obj_t* label = lv_label_create(b);
  lv_label_set_text(label, text);
  lv_obj_center(label);
  lv_obj_add_event_cb(b, onClick, LV_EVENT_CLICKED, userData);
  return b;
}

lv_obj_t* addHeader(lv_obj_t* screen, const char* title) {
  lv_obj_t* b = addButton(screen, LV_SYMBOL_LEFT, [](lv_event_t*) { back(); });
  lv_obj_set_size(b, 56, kHeaderHeight);
  lv_obj_align(b, LV_ALIGN_TOP_LEFT, 0, 0);
  lv_obj_t* label = lv_label_create(screen);
  lv_label_set_text(label, title);
  lv_obj_align(label, LV_ALIGN_TOP_MID, 0, 11);
  return label;
}

}  // namespace ui
