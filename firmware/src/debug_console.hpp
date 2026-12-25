// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// Serial commands, debug builds only:
//   tap X Y | press X Y [MS] | drag X0 Y0 X1 Y1 [MS] | shot | stat |
//   fakewifi | dropwifi | badwifi | outage (on/off)
//   testmode (default center, nothing stored until restart)
//   ip | symbols (on/off) | planes
//   emergency N (the Nth aircraft becomes an emergency for some time)
//   favtest (first call stores a favorite, second call checks and deletes it)
//   setup N (page of the first start) | nocard N (0: none, 1: wrong format, 2: empty)
//   led P4 P16 P17 (each 0 or 1)
#pragma once
#if CYD_DEBUG

#include "board/display.hpp"
#include "board/led.hpp"
#include "input/input.hpp"
#include "memory_watch.hpp"
#include "favorites.hpp"
#include "net/wifi_manager.hpp"
#include "radar/client.hpp"
#include "board/sd_card.hpp"
#include "board/sd_writer.hpp"
#include "power_watch.hpp"
#include "update/updater.hpp"
#include "radar/map_layer.hpp"
#include "radar/route_info.hpp"
#include "radar/view.hpp"
#include "settings.hpp"
#include "ui/emergency_view.hpp"
#include "ui/first_setup.hpp"
#include "ui/radar_view.hpp"
#include "ui/theme.hpp"
#include "ui/ui.hpp"

class DebugConsole {
 public:
  DebugConsole(Display& lcd, Input& input, WifiManager& wifi, AdsbClient& adsb)
      : lcd_(lcd), input_(input), wifi_(wifi), adsb_(adsb) {}

  void noteLoop(uint32_t ms) { slowestLoop_ = max(slowestLoop_, ms); }

  void poll() {
    while (Serial.available()) {
      const char c = Serial.read();
      if (c == '\n') {
        line_[len_] = 0;
        len_ = 0;
        run();
      } else if (c != '\r' && len_ < sizeof(line_) - 1) {
        line_[len_++] = c;
      }
    }
  }

 private:
  static bool onScreen(int x, int y) {
    return x >= 0 && x < kScreenW && y >= 0 && y < kScreenH;
  }

  void run() {
    // Tests restart the board often: that is not the power supply.
    if (strcmp(line_, "stat") == 0 || strcmp(line_, "testmode") == 0) power_watch::dismiss();
    int a, b, c, d;
    unsigned ms;
    bool ok = false;
    if (sscanf(line_, "tap %d %d", &a, &b) == 2) {
      ok = onScreen(a, b) && input_.simulate(a, b, a, b, 80);
    } else if (ms = 900; sscanf(line_, "press %d %d %u", &a, &b, &ms) >= 2) {
      ok = onScreen(a, b) && input_.simulate(a, b, a, b, ms);
    } else if (ms = 400; sscanf(line_, "drag %d %d %d %d %u", &a, &b, &c, &d, &ms) >= 4) {
      ok = onScreen(a, b) && onScreen(c, d) && input_.simulate(a, b, c, d, ms);
    } else if (sscanf(line_, "led %d %d %d", &a, &b, &c) == 3) {
      led::set(a, b, c);
      ok = true;
    } else if (strcmp(line_, "shot") == 0) {
      // Never show the user's own location.
      ok = settings::inTestMode();
      if (ok) shot();
    } else if (strcmp(line_, "sd") == 0) {
      sd_card::begin();
      map_layer::begin();
      route_info::begin();
      ok = true;
    } else if (strcmp(line_, "sdspeed") == 0) {
      sd_card::speedTest();
      ok = true;
    } else if (sscanf(line_, "sdwrite %d", &a) == 1) {
      sd_writer::test(a);
      ok = true;
    } else if (strncmp(line_, "update ", 7) == 0) {
      ok = updater::command(line_ + 7);
    } else if (strcmp(line_, "sdcheck") == 0) {
      sd_card::checkFiles();
      ok = true;
    } else if (sscanf(line_, "dips %d", &a) == 1) {
      memory_watch::setLimit(a);
      ok = true;
    } else if (strcmp(line_, "dips") == 0) {
      memory_watch::print();
      ok = true;
    } else if (strcmp(line_, "symbols") == 0) {
      radar_view::symbolTest = !radar_view::symbolTest;
      ok = true;
    } else if (char code[5]; sscanf(line_, "look %4s %d", code, &a) == 2) {
      // Center and range (in tenths of NM) at any airport on the card.
      auto r = settings::radar();
      ok = settings::inTestMode() && a >= 5 && a <= 2500 && map_layer::findAirport(code, r.lat, r.lon);
      r.setCenter(r.lat, r.lon);
      r.rangeNm = a / 10.0f;
      if (ok) view::setRegular(r);
      if (ok && ui::showing(radar_view::build)) ui::rebuild();
    } else if (strcmp(line_, "planes") == 0) {
      ok = settings::inTestMode();
      if (ok) radar_view::dump();
    } else if (sscanf(line_, "emergency %d", &a) == 1) {
      if (settings::inTestMode()) settings::setEmergencyNm(settings::kWorldwide);
      ok = adsb_.testEmergency(a);
    } else if (strcmp(line_, "favtest") == 0) {
      const auto* found = favorites::match("ABC123", "");
      if (found) {
        ok = favorites::removeTraffic(found->id);
        Serial.println("favtest: found and deleted");
      } else {
        favorites::Traffic t;
        strcpy(t.name, "~test");
        strcpy(t.target, "ABC123");
        ok = favorites::save(t) != 0;
        Serial.println("favtest: stored");
      }
      Serial.printf("favorites: %u views, %u traffic, old list %d\n",
                    (unsigned)favorites::views().size(), (unsigned)favorites::traffic().size(),
                    favorites::oldEntries());
    } else if (strcmp(line_, "ip") == 0) {
      Serial.printf("ip %s\n", wifi_.ip().c_str());
      ok = true;
    } else if (sscanf(line_, "setup %d", &a) == 1) {
      ok = a >= -1 && a < 4;
      if (ok) first_setup::test(a);
    } else if (sscanf(line_, "nocard %d", &a) == 1) {
      sd_card::pretend(sd_card::State(a));
      map_layer::begin();
      route_info::begin();
      ok = true;
    } else if (strcmp(line_, "weakpower") == 0) {
      power_watch::test();
      ok = true;
    } else if (strcmp(line_, "testmode") == 0) {
      settings::useTestRadar();
      favorites::useTestList();
      theme::select(0);
      view::setRegular(settings::radar());
      if (ui::showing(radar_view::build)) ui::rebuild();
      ok = true;
    } else if (strcmp(line_, "stat") == 0) {
      // Without names and addresses, the log may be shared.
      Serial.printf("wifi state=%d networks=%u scanning=%d\n", int(wifi_.state()),
                    (unsigned)wifi_.networks().size(), wifi_.scanning());
      const auto s = adsb_.status();
      Serial.printf("adsb ok=%d http=%d aircraft=%u took=%ums fetches=%u failures=%u last=%s/%u age=%us rssi=%d\n",
                    s.ok, s.httpCode, (unsigned)adsb_.count(), (unsigned)s.durationMs,
                    (unsigned)s.fetches, (unsigned)s.failures, s.problem,
                    (unsigned)s.problemBytes,
                    (unsigned)((millis() - s.receivedMs) / 1000), wifi_.rssi());
      const auto* f = view::followed();
      if (f) Serial.printf("following %s age=%us lost=%d\n", f->aircraft.callsign,
                           (unsigned)((millis() - f->receivedMs) / 1000), view::lost());
      Serial.printf("emergencies known=%u shown=%d\n", (unsigned)adsb_.emergencies().size(),
                    emergency_view::count().all);
      const auto m = map_layer::statistics();
      Serial.printf("map lines=%d dropped=%d read=%uus (map %u, cities %u) draw=%uus\n", m.lines,
                    m.dropped, (unsigned)m.readMicros, (unsigned)m.mapMicros,
                    (unsigned)m.cityMicros, (unsigned)m.drawMicros);
      Serial.printf("slowest loop %ums, layout %uus\n", (unsigned)slowestLoop_,
                    (unsigned)radar_view::layoutMicros);
      slowestLoop_ = 0;
      Serial.printf("lowest heap at a request %u (%s)\n", (unsigned)adsb_.lowestHeap, adsb_.lowestAt);
      Serial.printf("uptime %us reset reason %d, stack left loop=%u\n", (unsigned)(millis() / 1000),
                    int(esp_reset_reason()), (unsigned)uxTaskGetStackHighWaterMark(nullptr));
      // Only memory for normal data counts, not the 32-bit area.
      Serial.printf("heap free=%u min=%u largest=%u, touch errors=%u\n",
                    (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT),
                    (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT),
                    (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT),
                    (unsigned)input_.busErrors());
      Serial.printf("words free=%u, lists at %p, stack left adsb=%u\n",
                    (unsigned)(ESP.getFreeHeap() - heap_caps_get_free_size(MALLOC_CAP_8BIT)),
                    adsb_.listAddress(), (unsigned)adsb_.stackLeft());
      ok = true;
    } else if (strcmp(line_, "fakewifi") == 0) {
      wifi_.setFakeNetworks();
      ok = true;
    } else if (strcmp(line_, "dropwifi") == 0) {
      wifi_.testDrop();
      ok = true;
    } else if (strcmp(line_, "badwifi") == 0) {
      wifi_.testWrongPassword();
      ok = true;
    } else if (strcmp(line_, "outage") == 0) {
      adsb_.testOutage = !adsb_.testOutage;
      Serial.printf("outage %s\n", adsb_.testOutage ? "on" : "off");
      ok = true;
    }
    Serial.printf("%s: %s\n", ok ? "ok" : "error", line_);
  }

  // Display memory as run lengths of RGB565, one line per row.
  void shot() {
    static uint16_t row[kScreenW];
    Serial.printf("shot %d %d\n", kScreenW, kScreenH);
    for (int y = 0; y < kScreenH; ++y) {
      lcd_.readRect(0, y, kScreenW, 1, reinterpret_cast<lgfx::rgb565_t*>(row));
      Serial.print("r");
      for (int x = 0; x < kScreenW;) {
        int n = 1;
        while (x + n < kScreenW && row[x + n] == row[x]) ++n;
        Serial.printf(" %x:%x", n, row[x]);
        x += n;
      }
      Serial.print("\n");
    }
  }

  Display& lcd_;
  Input& input_;
  WifiManager& wifi_;
  AdsbClient& adsb_;
  char line_[64];
  size_t len_ = 0;
  uint32_t slowestLoop_ = 0;
};

#endif
