// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// Connects to one stored network and keeps the connection. Nothing blocks.
#pragma once

#include <Arduino.h>

#include <vector>

struct WifiNetwork {
  String ssid;
  int rssi = 0;
  bool secured = false;
};

class WifiManager {
 public:
  enum class State : uint8_t { NoNetwork, Connecting, Connected, NotFound, WrongPassword, Failed };

  void begin();  // connects to the stored network, if any
  void poll();   // call often

  void connect(const String& ssid, const String& password);  // stored on success
  void forget();

  void startScan();
  bool scanning() const { return scanning_; }
  const std::vector<WifiNetwork>& networks() const { return networks_; }
#if CYD_DEBUG
  void testDrop();           // lose the connection
  void testWrongPassword();  // stored credentials stay unchanged
  void setFakeNetworks();  // UI tests without showing real network names
#endif

  State state() const { return state_; }
#if CYD_DEBUG
  const String& ssid() const { return fake_.isEmpty() ? ssid_ : fake_; }
#else
  const String& ssid() const { return ssid_; }
#endif
  String ip() const;
  int rssi() const;
  // Changes whenever something visible changed.
  uint32_t revision() const { return revision_; }

 private:
  void setState(State s);
  void attempt(int channel = 0, const uint8_t* bssid = nullptr);
  void finishScan(int count);
  // A network can have several access points. The device takes the strongest one when
  // connecting, but nobody else moves it to a better one later.
  void lookForBetter();
  void finishLook(int count);

  static constexpr uint32_t kAttemptMs = 15000;
  static constexpr uint32_t kRetryMs = 20000;
  // The first attempt after a start often fails: the access point still knows the
  // connection from before.
  static constexpr uint32_t kFirstRetryMs = 2000;
  int failures_ = 0;  // since the last connection
  static constexpr size_t kMaxNetworks = 20;
  static constexpr int kWeakDbm = -67, kBetterDb = 10;
  static constexpr uint32_t kFirstLookMs = 20000;  // after connecting
  static constexpr uint32_t kLookMs = 600000;      // if nothing better was found

  State state_ = State::NoNetwork;
  String ssid_, password_;
  bool unsaved_ = false;
  bool scanning_ = false;
  bool clockStarted_ = false;
  bool looking_ = false;       // scan for a better access point
  float signal_ = 0;           // average, 0: not known yet
  uint32_t lastSignal_ = 0, lastLook_ = 0, lookAfter_ = 0;
  uint32_t since_ = 0;  // start of the attempt or time of the failure
  uint32_t revision_ = 0;
  std::vector<WifiNetwork> networks_;
#if CYD_DEBUG
  String fake_;  // shown instead of the real name
#endif
};
