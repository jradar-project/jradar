// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
#include "settings.hpp"

#include <Preferences.h>
#include <esp_partition.h>
#include <nvs_flash.h>

#include "radar/altitude_band.hpp"

namespace settings {
namespace {

class Store {
 public:
  explicit Store(bool readOnly) { p_.begin("cyd_radar", readOnly); }
  ~Store() { p_.end(); }
  Preferences* operator->() { return &p_; }

 private:
  Preferences p_;
};

Radar cachedRadar;
bool testMode = false;
int cachedEmergency = -1;  // not loaded yet
int cachedRings = -1;
int cachedTrafficOnly = -1;
int cachedZoom = -1;
int cachedPlanes = -1;
int cachedAircraftColor = -1, cachedRingColor = -1;

}  // namespace

// Reading opens read-write too, so that the first start creates the namespace.
int themeIndex() { return Store(false)->getInt("theme", 0); }
void setThemeIndex(int index) {
  if (!testMode) Store(false)->putInt("theme", index);
}

const Radar& radar() {
  static bool loaded = false;
  if (!loaded) {
    Store s(false);
    Radar r;
    r.lat = s->getFloat("lat", r.lat);
    r.lon = s->getFloat("lon", r.lon);
    r.rangeNm = s->getFloat("range", r.rangeNm);
    // Until version 0.5 the lower limit 0 included ground traffic.
    const int old = s->getInt("minfl", 0);
    r.minFl = s->getInt("low", old == 0 ? band::kGround : old);
    r.maxFl = s->getInt("high", s->getInt("maxfl", r.maxFl));
    if (!band::valid(r.minFl, r.maxFl)) {
      r.minFl = band::kGround;
      r.maxFl = band::kUnlimited;
    }
    s->getString("place", r.place.name, sizeof(r.place.name));
    r.place.lat = s->getFloat("placelat", 0);
    r.place.lon = s->getFloat("placelon", 0);
    cachedRadar = r;
    loaded = true;
  }
  return cachedRadar;
}

void setRadar(const Radar& r) {
  radar();  // make sure the cache is not loaded later over the new values
  cachedRadar = r;
  if (testMode) return;
  Store s(false);
  s->putFloat("lat", r.lat);
  s->putFloat("lon", r.lon);
  s->putFloat("range", r.rangeNm);
  s->putInt("low", r.minFl);
  s->putInt("high", r.maxFl);
  s->putString("place", r.place.name);
  s->putFloat("placelat", r.place.lat);
  s->putFloat("placelon", r.place.lon);
}

#if CYD_DEBUG
void useTestRadar() {
  radar();
  testMode = true;
  cachedRadar = Radar{};
  cachedEmergency = 0;
  cachedRings = 1;
  cachedTrafficOnly = 0;
  cachedZoom = 0;
  cachedPlanes = 1;
  cachedAircraftColor = cachedRingColor = 0;
}
bool inTestMode() { return testMode; }
#endif

WebPassword webPassword() {
  Store s(false);
  WebPassword p;
  p.set = s->isKey("websalt") && s->isKey("webhash") &&
          s->getBytes("websalt", p.salt, sizeof(p.salt)) == sizeof(p.salt) &&
          s->getBytes("webhash", p.hash, sizeof(p.hash)) == sizeof(p.hash);
  return p;
}

void setWebPassword(const WebPassword& p) {
  if (testMode) return;
  Store s(false);
  s->putBytes("websalt", p.salt, sizeof(p.salt));
  s->putBytes("webhash", p.hash, sizeof(p.hash));
}

bool webEnabled() { return Store(false)->getBool("web", false); }
void setWebEnabled(bool on) {
  if (!testMode) Store(false)->putBool("web", on);
}

int emergencyNm() {
  if (cachedEmergency < 0) cachedEmergency = Store(false)->getInt("emerg", 0);
  return cachedEmergency;
}
void setEmergencyNm(int nm) {
  cachedEmergency = nm;
  if (!testMode) Store(false)->putInt("emerg", nm);
}

bool rings() {
  if (cachedRings < 0) cachedRings = Store(false)->getBool("rings", true);
  return cachedRings;
}
void setRings(bool on) {
  cachedRings = on;
  if (!testMode) Store(false)->putBool("rings", on);
}

bool planes() {
  if (cachedPlanes < 0) cachedPlanes = Store(false)->getBool("planes", true);
  return cachedPlanes;
}
void setPlanes(bool on) {
  cachedPlanes = on;
  if (!testMode) Store(false)->putBool("planes", on);
}

int aircraftColor() {
  if (cachedAircraftColor < 0) cachedAircraftColor = Store(false)->getUChar("planecolor", 0);
  return cachedAircraftColor;
}
void setAircraftColor(int choice) {
  cachedAircraftColor = choice;
  if (!testMode) Store(false)->putUChar("planecolor", choice);
}

int ringColor() {
  if (cachedRingColor < 0) cachedRingColor = Store(false)->getUChar("ringcolor", 0);
  return cachedRingColor;
}
void setRingColor(int choice) {
  cachedRingColor = choice;
  if (!testMode) Store(false)->putUChar("ringcolor", choice);
}

bool plusZoomsIn() {
  if (cachedZoom < 0) cachedZoom = Store(false)->getBool("zoom", false);
  return cachedZoom;
}
void setPlusZoomsIn(bool on) {
  cachedZoom = on;
  if (!testMode) Store(false)->putBool("zoom", on);
}

// "layers" is from the time when there were only the five layers of airports.
uint32_t mapLayers() {
  if (testMode) return 0;
  Store s(false);
  return s->isKey("maplayers") ? s->getUInt("maplayers", 0) : s->getUShort("layers", 0);
}
void setMapLayers(uint32_t v) {
  if (!testMode) Store(false)->putUInt("maplayers", v);
}

bool updateSearch() { return Store(false)->getBool("upsearch", true); }
void setUpdateSearch(bool on) { Store(false)->putBool("upsearch", on); }
bool updateTest() { return Store(false)->getBool("uptest", false); }
void setUpdateTest(bool on) { Store(false)->putBool("uptest", on); }
int skippedUpdate() { return Store(false)->getInt("upskip", 0); }
int triedUpdate() { return Store(false)->getInt("uptried", 0); }
void setTriedUpdate(int version) { Store(false)->putInt("uptried", version); }
void setSkippedUpdate(int version) { Store(false)->putInt("upskip", version); }

bool trafficOnly() {
  if (cachedTrafficOnly < 0) cachedTrafficOnly = Store(false)->getBool("only", false);
  return cachedTrafficOnly;
}
void setTrafficOnly(bool on) {
  cachedTrafficOnly = on;
  if (!testMode) Store(false)->putBool("only", on);
}

WifiCredentials wifi() {
  Store s(false);
  WifiCredentials c;
  if (s->isKey("ssid")) c.ssid = s->getString("ssid");
  if (s->isKey("pass")) c.password = s->getString("pass");
  return c;
}

void setWifi(const WifiCredentials& c) {
  Store s(false);
  s->putString("ssid", c.ssid);
  s->putString("pass", c.password);
}

void clearWifi() {
  Store s(false);
  s->remove("ssid");
  s->remove("pass");
}

bool setupOpen() { return Store(false)->getBool("setup", false); }
void setSetupOpen(bool on) {
  if (!testMode && setupOpen() != on) Store(false)->putBool("setup", on);
}

void eraseAll() {
  // A dump of the memory can contain the password of the WiFi.
  if (const auto* dump = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_COREDUMP, nullptr)) {
    esp_partition_erase_range(dump, 0, dump->size);
  }
  nvs_flash_deinit();
  nvs_flash_erase();
  ESP.restart();
}

}  // namespace settings
