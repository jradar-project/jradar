// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// Web interface: one page (web/index.html) and a small JSON API, see the list in start().
// The server runs in its own task. It never touches settings or display:
// it reads a snapshot, and changes are done by poll() in the main loop.
#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>
#include <esp_http_server.h>

#include <functional>
#include <memory>
#include <mutex>
#include <vector>

#include "net/wifi_manager.hpp"
#include "radar/client.hpp"
#include "radar/map_layer.hpp"
#include "settings.hpp"
#include "ui/emergency_view.hpp"

class WebInterface {
 public:
  WebInterface(WifiManager& wifi, AdsbClient& adsb) : wifi_(wifi), adsb_(adsb) {}

  void begin();  // reads the stored password
  void poll();  // call from the main loop

  bool hasPassword() const { return hasPassword_; }
  bool enabled() const { return enabled_; }
  bool running() const { return server_ != nullptr; }
  void setEnabled(bool on);
  void setPassword(const String& password);  // ends all sessions, switches on
  static constexpr int kMinPassword = 8;

 private:
  struct Snapshot {
    settings::Radar view;
    AdsbClient::Status data;
    int aircraft = 0;
    int rssi = 0;
    bool following = false;
    char followed[80] = "";  // "DLH4AB, GS 396, ..."
    int emergencyNm = 0;
    std::vector<emergency_view::Brief> emergencies;
    bool rings = true, trafficOnly = false, plusZoomsIn = false, planes = true, dark = true;
    int aircraftColor = 0, ringColor = 0, theme = 0;
    bool weakPower = false, card = false, map = false;
    uint8_t layers[map_layer::kLayers] = {};
  };
  using Handler = esp_err_t (WebInterface::*)(httpd_req_t*);
  template <Handler H>
  static esp_err_t entry(httpd_req_t* r) {
    return (static_cast<WebInterface*>(r->user_ctx)->*H)(r);
  }

  void start();
  void stop();
  bool authorized(httpd_req_t* r);
  bool passwordMatches(const char* password);
  bool checkPassword(httpd_req_t* r, const char* password);
  bool readJson(httpd_req_t* r, JsonDocument& doc);

  esp_err_t page(httpd_req_t* r);
  esp_err_t login(httpd_req_t* r);
  esp_err_t logout(httpd_req_t* r);
  esp_err_t state(httpd_req_t* r);
  esp_err_t view(httpd_req_t* r);
  esp_err_t restart(httpd_req_t* r);
  esp_err_t factoryReset(httpd_req_t* r);
  esp_err_t favoriteList(httpd_req_t* r);
  esp_err_t viewSave(httpd_req_t* r);
  esp_err_t trafficSave(httpd_req_t* r);
  esp_err_t favoriteDelete(httpd_req_t* r);
  esp_err_t favoriteShow(httpd_req_t* r);
  esp_err_t places(httpd_req_t* r);
  esp_err_t updateState(httpd_req_t* r);
  esp_err_t updateAction(httpd_req_t* r);
  esp_err_t searchStart(httpd_req_t* r);
  esp_err_t searchResult(httpd_req_t* r);
  esp_err_t searchShow(httpd_req_t* r);
  esp_err_t emergency(httpd_req_t* r);
  esp_err_t display(httpd_req_t* r);

  template <class T>
  esp_err_t saveFavorite(httpd_req_t* r, const T& entry);

  // Runs the function in the main loop and waits for it. Returns false after a
  // timeout; it may still run later, so it must own its data.
  bool onMain(std::function<void()> work);
  struct Job {
    std::function<void()> work;
    SemaphoreHandle_t done = xSemaphoreCreateBinary();
    ~Job() { vSemaphoreDelete(done); }
  };

  static constexpr int kSessions = 3;
  static constexpr int kTokenLength = 32;

  WifiManager& wifi_;
  AdsbClient& adsb_;
  httpd_handle_t server_ = nullptr;
  bool enabled_ = false, hasPassword_ = false;
  uint32_t lastSnapshot_ = 0;

  std::mutex mutex_;  // guards everything below
  settings::WebPassword password_;
  char tokens_[kSessions][kTokenLength + 1] = {};
  int nextToken_ = 0;
  int failedLogins_ = 0;
  uint32_t blockedSince_ = 0, blockedMs_ = 0;
  Snapshot snapshot_;
  std::vector<std::shared_ptr<Job>> jobs_;
  bool restartRequested_ = false, eraseRequested_ = false;
  uint32_t restartAt_ = 0;
};
