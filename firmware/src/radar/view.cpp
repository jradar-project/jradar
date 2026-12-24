// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
#include "radar/view.hpp"

#include <algorithm>

#include "radar/altitude_band.hpp"
#include "radar/geo.hpp"

namespace view {
namespace {

constexpr float kMaxExtrapolation = 60;    // seconds
constexpr uint32_t kSearchAfterMs = 15000;  // without news
constexpr uint32_t kSearchEveryMs = 30000;
constexpr uint32_t kLostAfterMs = 90000;

AdsbClient* client = nullptr;
bool following = false, isMoved = false, wide = false;
Followed target;
char kept[sizeof(Aircraft::hex)] = "";
settings::Radar temporary;  // while following or moved
uint32_t lastSearch = 0, searchId = 0;

RadarQuery makeQuery() {
  const auto& cfg = active();
  RadarQuery q;
  q.lat = cfg.lat;
  q.lon = cfg.lon;
  // The screen is wider than the outer ring: cover it to the left and right.
  q.radiusNm = std::min(250.0f, cfg.rangeNm * 1.4f);
  q.minFl = wide ? band::kGround : cfg.minFl;
  q.maxFl = wide ? band::kUnlimited : cfg.maxFl;
  memcpy(q.always, following ? target.aircraft.hex : kept, sizeof(q.always));
  return q;
}

void moveCenter() {
  positionNow(target.aircraft, target.receivedMs, temporary.lat, temporary.lon);
}

}  // namespace

void positionNow(const Aircraft& a, uint32_t receivedMs, float& lat, float& lon) {
  lat = a.lat;
  lon = a.lon;
  if (!a.hasTrack || a.onGround) return;
  const float age = a.positionAge / 10.0f + (millis() - receivedMs) / 1000.0f;
  const auto o = geo::advance({}, a.speedKt, a.track, std::min(age, kMaxExtrapolation));
  lat += o.north / 60;
  lon += o.east / (60 * std::max(0.05f, cosf(lat * geo::kDegToRad)));
  if (lon > 180) lon -= 360;
  if (lon < -180) lon += 360;
}

void begin(AdsbClient& c) {
  client = &c;
  client->setQuery(makeQuery());
}

const settings::Radar& active() {
  return following || isMoved ? temporary : settings::radar();
}

void change(const settings::Radar& r) {
  if (following || isMoved) {
    temporary = r;
  } else {
    settings::setRadar(r);
  }
  client->setQuery(makeQuery());
}

void setRegular(const settings::Radar& r) {
  following = isMoved = false;
  settings::setRadar(r);
  client->setQuery(makeQuery());
}

void follow(const Aircraft& a, uint32_t receivedMs, bool only) {
  follow(a, receivedMs, only, active());
}

void follow(const Aircraft& a, uint32_t receivedMs, bool only, const settings::Radar& r) {
  temporary = r;
  target = {a, receivedMs, only};
  following = true;
  isMoved = false;
  lastSearch = searchId = 0;
  moveCenter();
  client->setQuery(makeQuery());
}

void backToRegular() {
  following = isMoved = false;
  client->setQuery(makeQuery());
}

void stopFollowing() {
  if (!following) return;
  following = false;
  isMoved = true;  // "temporary" already has center and range
  client->setQuery(makeQuery());
}

void move(float lat, float lon) {
  if (following) return;
  temporary = active();
  temporary.lat = constrain(lat, -85.0f, 85.0f);
  temporary.lon = lon > 180 ? lon - 360 : lon < -180 ? lon + 360 : lon;
  isMoved = true;
}

void keep(const char* hex) {
  if (!strcmp(kept, hex)) return;
  memset(kept, 0, sizeof(kept));
  strncpy(kept, hex, sizeof(kept) - 1);
  client->moveQuery(makeQuery());  // with the next regular request
}

void allAltitudes(bool on) {
  if (on == wide) return;
  wide = on;
  client->setQuery(makeQuery());
}

void moveDone() { client->setQuery(makeQuery()); }

void moveTo(float lat, float lon, const char* name) {
  if (following) return;
  move(lat, lon);
  temporary.setCenter(temporary.lat, temporary.lon, name);
  moveDone();
}

bool moved() { return isMoved; }

const Followed* followed() { return following ? &target : nullptr; }

bool lost() { return following && millis() - target.receivedMs > kLostAfterMs; }

void update(const Aircraft* seen, uint32_t receivedMs) {
  if (!following) return;
  if (seen && int32_t(receivedMs - target.receivedMs) > 0) {
    target.aircraft = *seen;
    target.receivedMs = receivedMs;
  }
  // Out of the area, for example after a longer time in the menus: search
  // worldwide.
  if (searchId) {
    auto r = client->lookupResult(AdsbClient::Follow);
    if (r.id != searchId) {
      searchId = 0;
    } else if (!r.running) {
      searchId = 0;
      if (!r.found.empty()) {
        target.aircraft = r.found[0];
        target.receivedMs = r.receivedMs;
        moveCenter();
        client->setQuery(makeQuery());
      }
    }
  } else if (millis() - target.receivedMs > kSearchAfterMs &&
             (!lastSearch || millis() - lastSearch > kSearchEveryMs)) {
    lastSearch = millis();
    AdsbClient::Lookup l;
    l.kind = AdsbClient::Lookup::Hex;
    snprintf(l.text, sizeof(l.text), "%s", target.aircraft.hex);
    searchId = client->lookUp(AdsbClient::Follow, {l});
  }
  moveCenter();
  client->moveQuery(makeQuery());
}

}  // namespace view
