// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// Settings that survive a restart (ESP32 NVS, not encrypted).
#pragma once

#include <Arduino.h>

namespace settings {

int themeIndex();
void setThemeIndex(int index);

// Radius of the outer ring in NM. The first three are for ground traffic.
inline constexpr float kRanges[] = {0.5f, 1, 1.5f, 5, 10, 25, 50, 100, 250};
inline constexpr float kMaxRangeNm = 250;  // adsb.fi does not answer for more
inline bool validRange(float nm) { return nm >= kRanges[0] && nm <= kMaxRangeNm; }

// The place that was chosen by its name: always on the map, even after the map was moved.
struct NamedPlace {
  char name[28] = "";  // ASCII, "Hamburg" or "EDDH/HAM", empty: none
  float lat = 0, lon = 0;
};

struct Radar {
  float lat = 50.0333f, lon = 8.5706f;  // Frankfurt airport until changed
  float rangeNm = 50;                   // outer ring
  int minFl = -1, maxFl = 500;          // see radar/altitude_band.hpp
  NamedPlace place;

  // Without a name for coordinates.
  void setCenter(float newLat, float newLon, const char* name = "") {
    lat = newLat;
    lon = newLon;
    place = {};
    strlcpy(place.name, name, sizeof(place.name));
    place.lat = lat;
    place.lon = lon;
  }
  // Empty if the center has no name, for example after the map was moved.
  const char* centerName() const {
    return fabsf(place.lat - lat) < 0.0005f && fabsf(place.lon - lon) < 0.0005f ? place.name : "";
  }
};
const Radar& radar();  // cached, cheap to call
void setRadar(const Radar& r);
#if CYD_DEBUG
// Default center and range until the next restart. Nothing is stored meanwhile,
// so tests neither show nor change the user's own values.
void useTestRadar();
bool inTestMode();
#endif

// Only a salted hash is stored, never the password.
struct WebPassword {
  bool set = false;
  uint8_t salt[16] = {};
  uint8_t hash[32] = {};
};
WebPassword webPassword();
void setWebPassword(const WebPassword& p);
bool webEnabled();
void setWebEnabled(bool on);

// Distance for emergency alerts in NM. 0: switched off.
constexpr int kWorldwide = 99999;
constexpr int kEmergencyChoices[] = {0, 100, 250, 500, 1000, kWorldwide};
constexpr int kMaxEmergencyNm = 10800;  // half around the earth
inline bool validEmergency(int nm) {
  return nm == 0 || nm == kWorldwide || (nm >= 10 && nm <= kMaxEmergencyNm);
}
int emergencyNm();
void setEmergencyNm(int nm);

bool rings();  // range rings on the radar
void setRings(bool on);

bool planes();  // aircraft symbols: planes, or arrows
void setPlanes(bool on);

// 0: color of the theme, otherwise see ui/palette.hpp.
int aircraftColor();
void setAircraftColor(int choice);
int ringColor();
void setRingColor(int choice);

// Meaning of + at the range: larger number (false) or closer look (true).
bool plusZoomsIn();
void setPlusZoomsIn(bool on);

// Two bits for each layer, see radar/map_layer.hpp.
uint32_t mapLayers();
void setMapLayers(uint32_t v);

// Updates: look for them once a day, also for versions that are being tested; the version
// that the user does not want.
bool updateSearch();
void setUpdateSearch(bool on);
bool updateTest();
void setUpdateTest(bool on);
int skippedUpdate();
void setSkippedUpdate(int version);
int triedUpdate();  // the last one that was installed
void setTriedUpdate(int version);

bool trafficOnly();  // show only marked favorites
void setTrafficOnly(bool on);

struct WifiCredentials {
  String ssid, password;
};
WifiCredentials wifi();
void setWifi(const WifiCredentials& c);
void clearWifi();

bool setupOpen();  // the first setup was begun, but not finished
void setSetupOpen(bool on);

// Back to the state of a new device: erases everything that is stored, also WiFi, favorites and
// what an error left in the memory for diagnosis. Restarts.
void eraseAll();

}  // namespace settings
