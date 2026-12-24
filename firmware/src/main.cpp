// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
#include <Arduino.h>

#include "board/display.hpp"
#include "board/led.hpp"
#include "board/sd_card.hpp"
#include "debug_console.hpp"
#include "favorites.hpp"
#include "input/input.hpp"
#include "memory_watch.hpp"
#include "net/wifi_manager.hpp"
#include "power_watch.hpp"
#include "radar/client.hpp"
#include "radar/map_layer.hpp"
#include "radar/route_info.hpp"
#include "radar/view.hpp"
#include "ui/emergency_view.hpp"
#include "ui/first_setup.hpp"
#include "ui/flight_search.hpp"
#include "ui/radar_view.hpp"
#include "ui/screens.hpp"
#include "ui/ui.hpp"
#include "update/updater.hpp"
#include "web/web_server.hpp"

static Display lcd;
static Input input;
static WifiManager wifi;
static AdsbClient adsb;
static WebInterface web(wifi, adsb);
#if CYD_DEBUG
static DebugConsole console(lcd, input, wifi, adsb);
#endif

void setup() {
  led::begin();
  Serial.begin(115200);
  Serial.printf("jRadar: boot, reset reason %d\n", int(esp_reset_reason()));
  power_watch::begin();
#if CYD_DEBUG
  heap_caps_register_failed_alloc_callback([](size_t size, uint32_t, const char* function) {
    // The file system tries another kind of memory first, then takes the normal one.
    if (!strcmp(function, "heap_caps_calloc_prefer")) return;
    Serial.printf("!! no memory: %u bytes for %s in %s, free %u, largest %u\n", (unsigned)size,
                  function, pcTaskGetName(nullptr), (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT),
                  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
  });
#endif
  memory_watch::begin();
  const bool lcdOk = lcd.init();
  lcd.setRotation(1);
  const bool touchOk = input.begin();
  const bool uiOk = ui::begin(lcd, input);
  if (uiOk) {
    screens::begin(wifi, web);
    favorites::load();
    view::begin(adsb);
    flight_search::begin(adsb);
    emergency_view::begin(adsb);
    radar_view::begin(adsb, wifi);
    ui::open(radar_view::build);
    if (first_setup::needed()) first_setup::start();
    ui::poll();
    lv_refr_now(nullptr);
  }
  lcd.setBrightness(160);
  // Takes a second if there is no card: after the first picture.
  sd_card::begin();
  map_layer::begin();
  route_info::begin();
  wifi.begin();
  adsb.begin();
  web.begin();
  Serial.printf("ready: display=%d touch=%d ui=%d heap=%u\n", lcdOk, touchOk,
                uiOk, (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT));
}

void loop() {
#if CYD_DEBUG
  console.poll();
  const uint32_t start = millis();
#endif
  power_watch::poll();
  wifi.poll();
  adsb.setOnline(wifi.state() == WifiManager::State::Connected);
  uint32_t wait;
  {
    memory_watch::During drawing(memory_watch::Ui, "lvgl");
    ui::poll();
    wait = constrain(lv_timer_handler(), 1u, 10u);
  }
  web.poll();
  updater::poll(wifi.state() == WifiManager::State::Connected);
  updater::confirm(adsb.status().hasData);
#if CYD_DEBUG && defined(CYD_TEST_FAULT)
  if (millis() > 8000) abort();  // a version that does not work, to test the way back
#endif
#if CYD_DEBUG
  console.noteLoop(millis() - start);
#endif
  delay(wait);
}
