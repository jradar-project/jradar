// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
#include "net/wifi_manager.hpp"

#include <WiFi.h>
#include <esp_wifi.h>

#include <algorithm>
#include <atomic>

#include "settings.hpp"

namespace {
// Written by the WiFi task, read by poll().
std::atomic<uint8_t> lastReason{0};

void onDisconnected(arduino_event_id_t, arduino_event_info_t info) {
  lastReason = info.wifi_sta_disconnected.reason;
}
}  // namespace

// Every received packet takes 2.3 KB until it is processed, however small it is,
// and the Arduino libraries allow 32 of them: more than the free memory. A burst of
// broadcasts in the home network was enough. Packets above the limit are sent again.
extern "C" esp_err_t __real_esp_wifi_init(const wifi_init_config_t* config);
extern "C" esp_err_t __wrap_esp_wifi_init(const wifi_init_config_t* config) {
  wifi_init_config_t c = *config;
  c.dynamic_rx_buf_num = 8;  // more than rx_ba_win (6) and a TCP window (4)
  return __real_esp_wifi_init(&c);
}

void WifiManager::begin() {
  WiFi.persistent(false);  // credentials are kept in settings
  WiFi.setAutoReconnect(false);
  WiFi.onEvent(onDisconnected, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  WiFi.setHostname("jradar");
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);  // otherwise the web interface answers late or not at all
  // The strongest access point of a network, not the first one found.
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
  const auto c = settings::wifi();
  if (c.ssid.isEmpty()) return;
  ssid_ = c.ssid;
  password_ = c.password;
  attempt();
}

void WifiManager::setState(State s) {
  if (s == state_) return;
  state_ = s;
  ++revision_;
}

void WifiManager::attempt(int channel, const uint8_t* bssid) {
  WiFi.disconnect();
  lastReason = 0;
  WiFi.begin(ssid_.c_str(), password_.isEmpty() ? nullptr : password_.c_str(), channel, bssid);
  since_ = millis();
  setState(State::Connecting);
}

void WifiManager::connect(const String& ssid, const String& password) {
  ssid_ = ssid;
  password_ = password;
  unsaved_ = true;
  ++revision_;
  attempt();
}

void WifiManager::forget() {
  settings::clearWifi();
  WiFi.disconnect();
  ssid_ = password_ = "";
  unsaved_ = false;
  ++revision_;
  setState(State::NoNetwork);
}

String WifiManager::ip() const { return WiFi.localIP().toString(); }
int WifiManager::rssi() const { return WiFi.RSSI(); }

void WifiManager::startScan() {
  if (scanning_) return;
  if (looking_) {  // the running scan finds all networks, too
    looking_ = false;
    scanning_ = true;
    ++revision_;
    return;
  }
  // The radio cannot scan during a connection attempt.
  if (state_ != State::Connected) WiFi.disconnect();
  scanning_ = WiFi.scanNetworks(true) != WIFI_SCAN_FAILED;
  ++revision_;
}

void WifiManager::finishScan(int count) {
  networks_.clear();
  for (int i = 0; i < count; ++i) {
    WifiNetwork n;
    n.ssid = WiFi.SSID(i);
    n.rssi = WiFi.RSSI(i);
    n.secured = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
    if (n.ssid.isEmpty()) continue;
    auto same = std::find_if(networks_.begin(), networks_.end(),
                             [&](const WifiNetwork& o) { return o.ssid == n.ssid; });
    if (same == networks_.end()) {
      networks_.push_back(n);
    } else if (n.rssi > same->rssi) {
      *same = n;
    }
  }
  WiFi.scanDelete();
  std::sort(networks_.begin(), networks_.end(),
            [](const WifiNetwork& a, const WifiNetwork& b) { return a.rssi > b.rssi; });
  if (networks_.size() > kMaxNetworks) networks_.resize(kMaxNetworks);
  scanning_ = false;
  ++revision_;
}

void WifiManager::lookForBetter() {
  const uint32_t now = millis();
  if (now - lastSignal_ >= 1000) {
    lastSignal_ = now;
    const int rssi = WiFi.RSSI();
    if (rssi < 0) signal_ = signal_ == 0 ? rssi : signal_ * 0.9f + rssi * 0.1f;
  }
  if (now - lastLook_ < lookAfter_ || signal_ >= kWeakDbm) return;
  lastLook_ = now;
  lookAfter_ = kLookMs;
  looking_ = WiFi.scanNetworks(true, false, false, 120) != WIFI_SCAN_FAILED;
}

void WifiManager::finishLook(int count) {
  looking_ = false;
  int best = -1;
  for (int i = 0; i < count; ++i) {
    if (WiFi.SSID(i) == ssid_ && (best < 0 || WiFi.RSSI(i) > WiFi.RSSI(best))) best = i;
  }
  const uint8_t* now = WiFi.BSSID();
  if (best >= 0 && now && memcmp(now, WiFi.BSSID(best), 6) && WiFi.RSSI(best) >= signal_ + kBetterDb) {
    Serial.printf("wifi: better access point, %d instead of %d dBm\n", int(WiFi.RSSI(best)), int(signal_));
    uint8_t bssid[6];
    memcpy(bssid, WiFi.BSSID(best), 6);
    const int channel = WiFi.channel(best);
    WiFi.scanDelete();
    // If this fails, the usual next attempt takes any access point.
    attempt(channel, bssid);
    return;
  }
  WiFi.scanDelete();
}

#if CYD_DEBUG
void WifiManager::testDrop() { WiFi.disconnect(); }
void WifiManager::testWrongPassword() { connect(ssid_, "not the password"); }

void WifiManager::setFakeNetworks() {
  fake_ = "Test network";
  networks_ = {{"Test network", -45, true},
               {"A very long network name 1234567", -60, true},
               {"Open guest", -72, false},
               {"Weak one", -88, true},
               {"Number five", -90, true},
               {"Number six", -91, true}};
  ++revision_;
}
#endif

void WifiManager::poll() {
  if (scanning_) {
    const int n = WiFi.scanComplete();
    if (n == WIFI_SCAN_RUNNING) return;
    finishScan(std::max(n, 0));
    if (state_ == State::Connecting) attempt();  // interrupted by the scan
    return;
  }

  if (looking_) {
    const int n = WiFi.scanComplete();
    if (n == WIFI_SCAN_RUNNING) return;
    // Meanwhile the connection may be lost or another network chosen.
    if (state_ == State::Connected && WiFi.status() == WL_CONNECTED) {
      finishLook(std::max(n, 0));
    } else {
      looking_ = false;
      WiFi.scanDelete();
      if (state_ == State::Connecting) attempt();  // interrupted by the scan
    }
    return;
  }

  const bool up = WiFi.status() == WL_CONNECTED;
  switch (state_) {
    case State::NoNetwork:
      break;
    case State::Connecting: {
      if (up) {
        if (unsaved_) settings::setWifi({ssid_, password_});
        unsaved_ = false;
        failures_ = 0;
        signal_ = 0;
        lastLook_ = millis();
        lookAfter_ = kFirstLookMs;
        setState(State::Connected);
        // Time from the internet, always UTC. It is asked again every hour by itself.
        if (!clockStarted_) configTime(0, 0, "pool.ntp.org", "time.cloudflare.com");
        clockStarted_ = true;
        break;
      }
      const uint8_t reason = lastReason;
      const bool timeout = millis() - since_ > kAttemptMs;
      State failure = State::Failed;
      if (reason == WIFI_REASON_NO_AP_FOUND) {
        failure = State::NotFound;
      } else if (reason == WIFI_REASON_AUTH_FAIL ||
                 reason == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT ||
                 reason == WIFI_REASON_HANDSHAKE_TIMEOUT) {
        failure = State::WrongPassword;
      }
      if (timeout || failure != State::Failed) {
        WiFi.disconnect();
        since_ = millis();
        ++failures_;
        setState(failure);
      }
      break;
    }
    case State::Connected:
      if (!up) attempt();
      else lookForBetter();
      break;
    default:  // failed: try a stored network again later
      if (!unsaved_ && !ssid_.isEmpty() && millis() - since_ > (failures_ < 3 ? kFirstRetryMs : kRetryMs)) {
        attempt();
      }
  }
}
