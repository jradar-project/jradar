// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
#include "web/web_server.hpp"

#include <ArduinoJson.h>
#include <PBKDF2_HMACBuilder.h>
#include <SHA2Builder.h>

#include "board/sd_card.hpp"
#include "power_watch.hpp"
#include "radar/aircraft.hpp"
#include "radar/map_layer.hpp"
#include "radar/view.hpp"
#include "favorites.hpp"
#include "ui/emergency_view.hpp"
#include "ui/flight_search.hpp"
#include "ui/palette.hpp"
#include "ui/plain.hpp"
#include "ui/radar_view.hpp"
#include "ui/screens.hpp"
#include "ui/theme.hpp"
#include "ui/ui.hpp"
#include "update/updater.hpp"
#include "version.hpp"
#include "web_page.h"

namespace {

constexpr int kMaxBody = 512;
constexpr uint32_t kIterations = 2000;

void derive(const char* password, const uint8_t* salt, uint8_t* out) {
  SHA256Builder sha;
  PBKDF2_HMACBuilder kdf(&sha);
  kdf.setPassword(password);
  kdf.setSalt(salt, sizeof(settings::WebPassword::salt));
  kdf.setIterations(kIterations);
  kdf.calculate();
  kdf.getBytes(out);
}

bool sameBytes(const void* a, const void* b, size_t n) {  // constant time
  const auto *x = static_cast<const uint8_t*>(a), *y = static_cast<const uint8_t*>(b);
  uint8_t diff = 0;
  while (n--) diff |= *x++ ^ *y++;
  return diff == 0;
}

void addHeaders(httpd_req_t* r) {
  httpd_resp_set_hdr(r, "Cache-Control", "no-store");
  httpd_resp_set_hdr(r, "X-Content-Type-Options", "nosniff");
  httpd_resp_set_hdr(r, "X-Frame-Options", "DENY");
}

esp_err_t sendJson(httpd_req_t* r, const JsonDocument& doc, const char* status = "200 OK") {
  char buf[1024];
  const size_t n = serializeJson(doc, buf, sizeof(buf));
  addHeaders(r);
  httpd_resp_set_status(r, status);
  httpd_resp_set_type(r, "application/json");
  return httpd_resp_send(r, buf, n);
}

const char kBusy[] = "The device is busy. Please try again.";
const char* const kKinds[] = {"flight", "aircraft"};

// Sends JSON of any length in small pieces.
class ChunkWriter {
 public:
  explicit ChunkWriter(httpd_req_t* r) : r_(r) {}
  size_t write(uint8_t c) {
    buf_[n_++] = char(c);
    if (n_ == sizeof(buf_)) flush();
    return 1;
  }
  size_t write(const uint8_t* s, size_t n) {
    for (size_t i = 0; i < n; ++i) write(s[i]);
    return n;
  }
  void flush() {
    if (n_) httpd_resp_send_chunk(r_, buf_, n_);
    n_ = 0;
  }

 private:
  httpd_req_t* r_;
  char buf_[256];
  size_t n_ = 0;
};

esp_err_t sendOk(httpd_req_t* r) {
  JsonDocument doc;
  doc["ok"] = true;
  return sendJson(r, doc);
}

esp_err_t sendError(httpd_req_t* r, const char* status, const char* text) {
  JsonDocument doc;
  doc["error"] = text;
  return sendJson(r, doc, status);
}

}  // namespace

void WebInterface::begin() {
  password_ = settings::webPassword();
  hasPassword_ = password_.set;
  enabled_ = hasPassword_ && settings::webEnabled();
}

void WebInterface::setEnabled(bool on) {
  enabled_ = on && hasPassword_;
  settings::setWebEnabled(enabled_);
}

void WebInterface::setPassword(const String& password) {
  settings::WebPassword p;
  p.set = true;
  esp_fill_random(p.salt, sizeof(p.salt));
  derive(password.c_str(), p.salt, p.hash);
  settings::setWebPassword(p);
  {
    std::lock_guard<std::mutex> lock(mutex_);
    password_ = p;
    memset(tokens_, 0, sizeof(tokens_));
    failedLogins_ = 0;
    blockedMs_ = 0;
  }
  hasPassword_ = true;
  setEnabled(true);
}

void WebInterface::start() {
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.stack_size = 6144;
  config.max_open_sockets = 3;
  config.lru_purge_enable = true;  // a new connection replaces the oldest idle one
  config.core_id = 0;
  config.task_priority = 2;
  config.max_uri_handlers = 24;
  config.recv_wait_timeout = 5;
  config.send_wait_timeout = 5;
  if (httpd_start(&server_, &config) != ESP_OK) {
    server_ = nullptr;
    return;
  }
  const httpd_uri_t routes[] = {
      {.uri = "/", .method = HTTP_GET, .handler = entry<&WebInterface::page>, .user_ctx = this},
      {.uri = "/api/state", .method = HTTP_GET, .handler = entry<&WebInterface::state>, .user_ctx = this},
      {.uri = "/api/login", .method = HTTP_POST, .handler = entry<&WebInterface::login>, .user_ctx = this},
      {.uri = "/api/logout", .method = HTTP_POST, .handler = entry<&WebInterface::logout>, .user_ctx = this},
      {.uri = "/api/view", .method = HTTP_POST, .handler = entry<&WebInterface::view>, .user_ctx = this},
      {.uri = "/api/favorites", .method = HTTP_GET, .handler = entry<&WebInterface::favoriteList>, .user_ctx = this},
      {.uri = "/api/views", .method = HTTP_POST, .handler = entry<&WebInterface::viewSave>, .user_ctx = this},
      {.uri = "/api/traffic", .method = HTTP_POST, .handler = entry<&WebInterface::trafficSave>, .user_ctx = this},
      {.uri = "/api/favorites/delete", .method = HTTP_POST, .handler = entry<&WebInterface::favoriteDelete>, .user_ctx = this},
      {.uri = "/api/favorites/show", .method = HTTP_POST, .handler = entry<&WebInterface::favoriteShow>, .user_ctx = this},
      {.uri = "/api/display", .method = HTTP_POST, .handler = entry<&WebInterface::display>, .user_ctx = this},
      {.uri = "/api/emergency", .method = HTTP_POST, .handler = entry<&WebInterface::emergency>, .user_ctx = this},
      {.uri = "/api/search", .method = HTTP_POST, .handler = entry<&WebInterface::searchStart>, .user_ctx = this},
      {.uri = "/api/search", .method = HTTP_GET, .handler = entry<&WebInterface::searchResult>, .user_ctx = this},
      {.uri = "/api/search/show", .method = HTTP_POST, .handler = entry<&WebInterface::searchShow>, .user_ctx = this},
      {.uri = "/api/places", .method = HTTP_POST, .handler = entry<&WebInterface::places>, .user_ctx = this},
      {.uri = "/api/update", .method = HTTP_GET, .handler = entry<&WebInterface::updateState>, .user_ctx = this},
      {.uri = "/api/update", .method = HTTP_POST, .handler = entry<&WebInterface::updateAction>, .user_ctx = this},
      {.uri = "/api/restart", .method = HTTP_POST, .handler = entry<&WebInterface::restart>, .user_ctx = this},
      {.uri = "/api/reset", .method = HTTP_POST, .handler = entry<&WebInterface::factoryReset>, .user_ctx = this},
  };
  for (const auto& route : routes) httpd_register_uri_handler(server_, &route);
}

void WebInterface::stop() {
  httpd_stop(server_);
  server_ = nullptr;
}

void WebInterface::poll() {
  const bool wanted = enabled_ && wifi_.state() == WifiManager::State::Connected;
  if (wanted && !server_) start();

  const uint32_t now = millis();
  std::vector<std::shared_ptr<Job>> jobs;
  bool restartNow = false, eraseNow = false;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    jobs.swap(jobs_);
    restartNow = restartRequested_ && int32_t(now - restartAt_) >= 0;
    eraseNow = eraseRequested_;
  }
  for (auto& job : jobs) {
    job->work();
    xSemaphoreGive(job->done);
  }
  if (restartNow && eraseNow) settings::eraseAll();
  if (restartNow) ESP.restart();
  if (!wanted && server_) stop();
  if (!server_) return;

  if (!jobs.empty() || now - lastSnapshot_ > 500) {
    lastSnapshot_ = now;
    Snapshot s;
    s.view = view::active();
    if (const auto* f = view::followed()) {
      s.following = true;
      const auto& a = f->aircraft;
      const int n = snprintf(s.followed, sizeof(s.followed), "%s, ", a.callsign[0] ? a.callsign : a.registration[0] ? a.registration : a.hex);
      radar_view::formatFollowed(s.followed + n, sizeof(s.followed) - n, ", ");
    }
    s.emergencyNm = settings::emergencyNm();
    s.emergencies = emergency_view::briefs();
    s.rings = settings::rings();
    s.trafficOnly = settings::trafficOnly();
    s.plusZoomsIn = settings::plusZoomsIn();
    s.planes = settings::planes();
    s.dark = theme::current().dark;
    s.aircraftColor = settings::aircraftColor();
    s.ringColor = settings::ringColor();
    s.theme = theme::currentIndex();
    s.weakPower = power_watch::weak();
    s.card = sd_card::state() == sd_card::State::Ready;
    s.map = map_layer::available();
    for (int i = 0; i < map_layer::kLayers; ++i) s.layers[i] = uint8_t(map_layer::mode(map_layer::Layer(i)));
    s.data = adsb_.status();
    s.aircraft = adsb_.count();
    s.rssi = wifi_.rssi();
    std::lock_guard<std::mutex> lock(mutex_);
    snapshot_ = s;
  }
}

bool WebInterface::onMain(std::function<void()> work) {
  auto job = std::make_shared<Job>();
  job->work = std::move(work);
  {
    std::lock_guard<std::mutex> lock(mutex_);
    jobs_.push_back(job);
  }
  return xSemaphoreTake(job->done, pdMS_TO_TICKS(3000)) == pdTRUE;
}

bool WebInterface::authorized(httpd_req_t* r) {
  char token[kTokenLength + 1];
  size_t size = sizeof(token);
  if (httpd_req_get_cookie_val(r, "session", token, &size) == ESP_OK &&
      strlen(token) == kTokenLength) {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& t : tokens_) {
      if (t[0] && sameBytes(t, token, kTokenLength)) return true;
    }
  }
  sendError(r, "401 Unauthorized", "Please log in.");
  return false;
}

bool WebInterface::readJson(httpd_req_t* r, JsonDocument& doc) {
  // Forms of other web sites cannot send this content type.
  char type[40] = "";
  httpd_req_get_hdr_value_str(r, "Content-Type", type, sizeof(type));
  char body[kMaxBody + 1];
  if (strncmp(type, "application/json", 16) != 0 || r->content_len > kMaxBody) {
    sendError(r, "400 Bad Request", "Invalid request.");
    return false;
  }
  size_t have = 0;
  while (have < r->content_len) {
    const int n = httpd_req_recv(r, body + have, r->content_len - have);
    if (n <= 0) return false;
    have += n;
  }
  body[have] = 0;
  if (deserializeJson(doc, body, have) || !doc.is<JsonObject>()) {
    sendError(r, "400 Bad Request", "Invalid request.");
    return false;
  }
  return true;
}

esp_err_t WebInterface::page(httpd_req_t* r) {
  addHeaders(r);
  httpd_resp_set_hdr(r, "Content-Encoding", "gzip");
  httpd_resp_set_hdr(r, "Content-Security-Policy",
                     "default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; "
                     "connect-src 'self'; form-action 'none'; base-uri 'none'");
  httpd_resp_set_type(r, "text/html");
  return httpd_resp_send(r, reinterpret_cast<const char*>(kWebPage), sizeof(kWebPage));
}

bool WebInterface::passwordMatches(const char* password) {
  settings::WebPassword p;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    p = password_;
  }
  uint8_t hash[sizeof(p.hash)];
  derive(password, p.salt, hash);
  return p.set && sameBytes(hash, p.hash, sizeof(hash));
}

// Answers the request itself if the password is wrong or there were too many attempts.
bool WebInterface::checkPassword(httpd_req_t* r, const char* password) {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (blockedMs_ && millis() - blockedSince_ < blockedMs_) {
      sendError(r, "429 Too Many Requests", "Too many attempts. Please wait a moment.");
      return false;
    }
  }
  const bool ok = passwordMatches(password);
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (ok) {
      failedLogins_ = 0;
      blockedMs_ = 0;
    } else if (++failedLogins_ >= 3) {  // from the third failure on: 2, 4, 8 ... up to 60 seconds
      blockedMs_ = min(60000, 1000 << min(failedLogins_ - 2, 6));
      blockedSince_ = millis();
    }
  }
  if (!ok) sendError(r, "403 Forbidden", "Wrong password.");
  return ok;
}

esp_err_t WebInterface::login(httpd_req_t* r) {
  JsonDocument doc;
  if (!readJson(r, doc)) return ESP_FAIL;
  if (!checkPassword(r, doc["password"] | "")) return ESP_OK;
  char cookie[96];
  {
    std::lock_guard<std::mutex> lock(mutex_);
    uint8_t random[kTokenLength / 2];
    esp_fill_random(random, sizeof(random));
    char* token = tokens_[nextToken_];
    nextToken_ = (nextToken_ + 1) % kSessions;
    for (size_t i = 0; i < sizeof(random); ++i) sprintf(token + 2 * i, "%02x", random[i]);
    snprintf(cookie, sizeof(cookie), "session=%s; Path=/; HttpOnly; SameSite=Strict", token);
  }
  httpd_resp_set_hdr(r, "Set-Cookie", cookie);
  return sendOk(r);
}

esp_err_t WebInterface::logout(httpd_req_t* r) {
  if (!authorized(r)) return ESP_OK;
  char token[kTokenLength + 1];
  size_t size = sizeof(token);
  httpd_req_get_cookie_val(r, "session", token, &size);
  std::lock_guard<std::mutex> lock(mutex_);
  for (auto& t : tokens_) {
    if (t[0] && sameBytes(t, token, kTokenLength)) t[0] = 0;
  }
  return sendOk(r);
}

esp_err_t WebInterface::state(httpd_req_t* r) {
  if (!authorized(r)) return ESP_OK;
  Snapshot s;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    s = snapshot_;
  }
  JsonDocument doc;
  doc["version"] = kVersion;
  doc["uptime"] = millis() / 1000;
  doc["heap"] = heap_caps_get_free_size(MALLOC_CAP_8BIT);
  doc["heapMin"] = heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT);
  doc["rssi"] = s.rssi;
  JsonObject v = doc["view"].to<JsonObject>();
  v["lat"] = s.view.lat;
  v["lon"] = s.view.lon;
  v["range"] = s.view.rangeNm;
  v["low"] = s.view.minFl;
  v["high"] = s.view.maxFl;
  v["following"] = s.following;
  v["followed"] = s.followed;
  v["place"] = s.view.centerName();
  doc["emergencyNm"] = s.emergencyNm;
  JsonArray emergencies = doc["emergencies"].to<JsonArray>();
  for (const auto& e : s.emergencies) {
    JsonObject o = emergencies.add<JsonObject>();
    o["code"] = e.code;
    o["name"] = e.name;
    o["type"] = e.type;
    o["nm"] = e.nm;
    o["hex"] = e.hex;
  }
  doc["rings"] = s.rings;
  doc["trafficOnly"] = s.trafficOnly;
  doc["plusZoomsIn"] = s.plusZoomsIn;
  doc["planes"] = s.planes;
  doc["dark"] = s.dark;
  doc["aircraftColor"] = s.aircraftColor;
  doc["ringColor"] = s.ringColor;
  doc["theme"] = s.theme;
  doc["card"] = s.card;
  doc["weakPower"] = s.weakPower;
  JsonArray layers = doc["layers"].to<JsonArray>();
  for (int i = 0; s.map && i < map_layer::kLayers; ++i) layers.add(s.layers[i]);
  JsonObject d = doc["data"].to<JsonObject>();
  d["has"] = s.data.hasData;
  d["ok"] = s.data.ok;
  d["http"] = s.data.httpCode;
  d["age"] = (millis() - s.data.receivedMs) / 1000;
  d["aircraft"] = s.aircraft;
  return sendJson(r, doc);
}

namespace {
// The name of the center, if it was chosen from the list of places.
std::string placeOf(const JsonDocument& doc) {
  std::string name = ui::plain(doc["place"] | "");
  for (char& c : name) {
    if (c < ' ') c = ' ';
  }
  return name.substr(0, sizeof(settings::NamedPlace::name) - 1);
}
}  // namespace

esp_err_t WebInterface::view(httpd_req_t* r) {
  if (!authorized(r)) return ESP_OK;
  JsonDocument doc;
  if (!readJson(r, doc)) return ESP_FAIL;
  const float lat = doc["lat"] | NAN, lon = doc["lon"] | NAN, range = doc["range"] | NAN;
  const int low = doc["low"] | -99, high = doc["high"] | -99;
  // Written so that NAN fails, too.
  const bool ok = fabsf(lat) <= 85 && fabsf(lon) <= 180 && settings::validRange(range) &&
                  band::valid(low, high);
  if (!ok) return sendError(r, "400 Bad Request", "A value is out of range.");
  settings::Radar v;
  v.setCenter(lat, lon, placeOf(doc).c_str());
  v.rangeNm = range;
  v.minFl = low;
  v.maxFl = high;
  const bool done = onMain([v] {
    view::setRegular(v);
    screens::refreshAfterChange();
  });
  return done ? sendOk(r) : sendError(r, "503 Service Unavailable", kBusy);
}

esp_err_t WebInterface::restart(httpd_req_t* r) {
  if (!authorized(r)) return ESP_OK;
  JsonDocument doc;
  if (!readJson(r, doc)) return ESP_FAIL;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    restartRequested_ = true;
    restartAt_ = millis() + 1000;  // time to deliver the answer
  }
  return sendOk(r);
}

// For a device whose display is broken. The session alone is not enough for this.
esp_err_t WebInterface::factoryReset(httpd_req_t* r) {
  if (!authorized(r)) return ESP_OK;
  JsonDocument doc;
  if (!readJson(r, doc)) return ESP_FAIL;
  if (!checkPassword(r, doc["password"] | "")) return ESP_OK;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    restartRequested_ = eraseRequested_ = true;
    restartAt_ = millis() + 1000;
  }
  return sendOk(r);
}

esp_err_t WebInterface::favoriteList(httpd_req_t* r) {
  if (!authorized(r)) return ESP_OK;
  struct Lists {
    std::vector<favorites::View> views;
    std::vector<favorites::Traffic> traffic;
  };
  auto lists = std::make_shared<Lists>();
  if (!onMain([lists] { *lists = {favorites::views(), favorites::traffic()}; })) {
    return sendError(r, "503 Service Unavailable", kBusy);
  }
  JsonDocument doc;
  doc["max"] = favorites::kMax;
  JsonArray views = doc["views"].to<JsonArray>();
  for (const auto& v : lists->views) {
    JsonObject o = views.add<JsonObject>();
    o["id"] = v.id;
    o["name"] = v.name;
    o["lat"] = v.lat;
    o["lon"] = v.lon;
    o["range"] = v.rangeNm;
    o["low"] = v.minFl;
    o["high"] = v.maxFl;
    o["rings"] = v.rings();
    o["place"] = v.radar().centerName();
  }
  JsonArray traffic = doc["traffic"].to<JsonArray>();
  for (const auto& t : lists->traffic) {
    JsonObject o = traffic.add<JsonObject>();
    o["id"] = t.id;
    o["name"] = t.name;
    o["kind"] = kKinds[int(t.kind)];
    o["target"] = t.target;
    o["marked"] = t.marked;
  }
  addHeaders(r);
  httpd_resp_set_type(r, "application/json");
  ChunkWriter writer(r);
  serializeJson(doc, writer);
  writer.flush();
  return httpd_resp_send_chunk(r, nullptr, 0);
}

template <class T>
esp_err_t WebInterface::saveFavorite(httpd_req_t* r, const T& entry) {
  auto id = std::make_shared<uint16_t>(0);
  if (!onMain([entry, id] {
        *id = favorites::save(entry);
        screens::refreshAfterChange();
      })) {
    return sendError(r, "503 Service Unavailable", kBusy);
  }
  if (*id) return sendOk(r);
  return sendError(r, "409 Conflict",
                   entry.id ? "This favorite does not exist any more." : "The list is full.");
}

esp_err_t WebInterface::viewSave(httpd_req_t* r) {
  if (!authorized(r)) return ESP_OK;
  JsonDocument doc;
  if (!readJson(r, doc)) return ESP_FAIL;
  favorites::View v;
  const char* name = doc["name"] | "";
  if (strlen(name) >= sizeof(v.name)) return sendError(r, "400 Bad Request", "The name is too long.");
  strcpy(v.name, name);
  v.id = doc["id"] | 0;
  settings::Radar radar;
  radar.setCenter(doc["lat"] | NAN, doc["lon"] | NAN, placeOf(doc).c_str());
  radar.rangeNm = doc["range"] | NAN;
  radar.minFl = doc["low"] | -99;
  radar.maxFl = doc["high"] | -99;
  v.set(radar, doc["rings"] | true);
  if (!favorites::valid(v)) {
    return sendError(r, "400 Bad Request", "A value is missing or not valid.");
  }
  return saveFavorite(r, v);
}

esp_err_t WebInterface::trafficSave(httpd_req_t* r) {
  if (!authorized(r)) return ESP_OK;
  JsonDocument doc;
  if (!readJson(r, doc)) return ESP_FAIL;
  favorites::Traffic t;
  const char *name = doc["name"] | "", *kind = doc["kind"] | "", *target = doc["target"] | "";
  if (strlen(name) >= sizeof(t.name)) return sendError(r, "400 Bad Request", "The name is too long.");
  strcpy(t.name, name);
  bool ok = strlen(target) < sizeof(t.target) && (!strcmp(kind, kKinds[0]) || !strcmp(kind, kKinds[1]));
  if (ok) {
    strcpy(t.target, target);
    t.kind = strcmp(kind, kKinds[0]) ? favorites::Kind::Aircraft : favorites::Kind::Flight;
    t.marked = doc["marked"] | true;
    t.id = doc["id"] | 0;
    ok = favorites::valid(t);
  }
  if (!ok) return sendError(r, "400 Bad Request", "A value is missing or not valid.");
  return saveFavorite(r, t);
}

esp_err_t WebInterface::favoriteDelete(httpd_req_t* r) {
  if (!authorized(r)) return ESP_OK;
  JsonDocument doc;
  if (!readJson(r, doc)) return ESP_FAIL;
  const uint16_t id = doc["id"] | 0;
  const bool isView = !strcmp(doc["list"] | "", "views");
  if (!onMain([id, isView] {
        isView ? favorites::removeView(id) : favorites::removeTraffic(id);
        screens::refreshAfterChange();
      })) {
    return sendError(r, "503 Service Unavailable", kBusy);
  }
  return sendOk(r);
}

esp_err_t WebInterface::favoriteShow(httpd_req_t* r) {
  if (!authorized(r)) return ESP_OK;
  JsonDocument doc;
  if (!readJson(r, doc)) return ESP_FAIL;
  const uint16_t id = doc["id"] | 0;
  const bool isView = !strcmp(doc["list"] | "", "views");
  auto found = std::make_shared<bool>(false);
  if (!onMain([id, isView, found] {
        const auto* v = isView ? favorites::findView(id) : nullptr;
        const auto* t = isView ? nullptr : favorites::findTraffic(id);
        *found = v || t;
        if (v) flight_search::show(*v);
        if (t) flight_search::show(*t);
      })) {
    return sendError(r, "503 Service Unavailable", kBusy);
  }
  return *found ? sendOk(r) : sendError(r, "404 Not Found", "This favorite does not exist any more.");
}

esp_err_t WebInterface::emergency(httpd_req_t* r) {
  if (!authorized(r)) return ESP_OK;
  JsonDocument doc;
  if (!readJson(r, doc)) return ESP_FAIL;
  if (doc["show"].is<const char*>()) {
    auto found = std::make_shared<bool>(false);
    const std::string hex = doc["show"].as<const char*>();
    if (!onMain([hex, found] { *found = emergency_view::followOnMap(hex.c_str()); })) return sendError(r, "503 Service Unavailable", kBusy);
    return *found ? sendOk(r) : sendError(r, "404 Not Found", "This emergency is over.");
  }
  const int nm = doc["distance"] | -1;
  if (!settings::validEmergency(nm)) return sendError(r, "400 Bad Request", "A value is out of range.");
  const bool done = onMain([nm] {
    settings::setEmergencyNm(nm);
    emergency_view::applySettings();
    screens::refreshAfterChange();
  });
  return done ? sendOk(r) : sendError(r, "503 Service Unavailable", kBusy);
}

esp_err_t WebInterface::display(httpd_req_t* r) {
  if (!authorized(r)) return ESP_OK;
  JsonDocument doc;
  if (!readJson(r, doc)) return ESP_FAIL;
  const bool hasRings = doc["rings"].is<bool>(), hasOnly = doc["trafficOnly"].is<bool>(),
             hasPlus = doc["plusZoomsIn"].is<bool>(), hasPlanes = doc["planes"].is<bool>(),
             hasAircraft = doc["aircraftColor"].is<int>(), hasRing = doc["ringColor"].is<int>();
  const int aircraft = doc["aircraftColor"] | 0, ring = doc["ringColor"] | 0;
  const int newTheme = doc["theme"] | -1, layer = doc["layer"] | -1, mode = doc["mode"] | -1;
  const bool hasTheme = !doc["theme"].isNull(), hasLayer = !doc["layer"].isNull();
  if (!palette::valid(aircraft) || !palette::valid(ring) ||
      (hasTheme && (newTheme < 0 || newTheme >= theme::count())) ||
      (hasLayer && (layer < 0 || layer >= map_layer::kLayers || mode < 0 || mode > 2))) {
    return sendError(r, "400 Bad Request", "A value is out of range.");
  }
  if (!hasRings && !hasOnly && !hasPlus && !hasPlanes && !hasAircraft && !hasRing && !hasTheme && !hasLayer) {
    return sendError(r, "400 Bad Request", "A value is missing.");
  }
  const bool rings = doc["rings"] | false, only = doc["trafficOnly"] | false,
             plus = doc["plusZoomsIn"] | false, planes = doc["planes"] | true;
  const bool done = onMain([=] {
    if (hasRings) settings::setRings(rings);
    if (hasOnly) settings::setTrafficOnly(only);
    if (hasPlus) settings::setPlusZoomsIn(plus);
    if (hasPlanes) settings::setPlanes(planes);
    if (hasAircraft) settings::setAircraftColor(aircraft);
    if (hasRing) settings::setRingColor(ring);
    if (hasLayer) map_layer::setMode(map_layer::Layer(layer), map_layer::Mode(mode));
    if (hasTheme) {
      theme::select(newTheme);
      settings::setThemeIndex(newTheme);
    }
    screens::refreshAfterChange();
  });
  return done ? sendOk(r) : sendError(r, "503 Service Unavailable", kBusy);
}

esp_err_t WebInterface::updateState(httpd_req_t* r) {
  if (!authorized(r)) return ESP_OK;
  static const char* const kStates[] = {"idle", "checking", "newest", "available", "loading", "ready", "installing", "failed"};
  const auto s = updater::status();
  JsonDocument doc;
  doc["possible"] = updater::configured();
  doc["state"] = kStates[int(s.state)];
  doc["running"] = kVersion;
  doc["name"] = s.name;
  doc["doneKb"] = s.doneKb;
  doc["totalKb"] = s.totalKb;
  doc["problem"] = s.problem;
  doc["filling"] = s.filling;
  doc["wentBack"] = updater::wentBack();
  doc["cardIncomplete"] = updater::cardIncomplete();
  doc["card"] = sd_card::state() == sd_card::State::Ready;
  doc["ago"] = updater::checkedAgo();
  doc["daily"] = settings::updateSearch();
  doc["test"] = settings::updateTest();
  JsonArray changes = doc["changes"].to<JsonArray>();
  if (s.state == updater::State::Available && !s.filling) {
    for (const auto& c : updater::changes()) {
      JsonObject o = changes.add<JsonObject>();
      o["name"] = c.name;
      JsonArray t = o["text"].to<JsonArray>();
      for (const auto& line : c.text) t.add(line);
    }
  }
  addHeaders(r);
  httpd_resp_set_type(r, "application/json");
  ChunkWriter writer(r);
  serializeJson(doc, writer);
  writer.flush();
  return httpd_resp_send_chunk(r, nullptr, 0);
}

esp_err_t WebInterface::updateAction(httpd_req_t* r) {
  if (!authorized(r)) return ESP_OK;
  JsonDocument doc;
  if (!readJson(r, doc)) return ESP_FAIL;
  const std::string action = doc["action"] | "";
  const bool hasDaily = doc["daily"].is<bool>(), hasTest = doc["test"].is<bool>();
  const bool daily = doc["daily"] | false, test = doc["test"] | false;
  static constexpr struct { const char* name; void (*run)(); } kActions[] = {
      {"check", updater::check}, {"load", updater::load}, {"install", updater::install}, {"later", updater::later},
      {"skip", updater::skip}, {"cancel", updater::cancel}, {"fill", [] { updater::checkOwn(); }}};
  void (*run)() = nullptr;
  for (const auto& a : kActions) {
    if (action == a.name) run = a.run;
  }
  if (!run && !hasDaily && !hasTest) return sendError(r, "400 Bad Request", "A value is missing.");
  const bool done = onMain([=] {
    if (hasDaily) settings::setUpdateSearch(daily);
    if (hasTest) settings::setUpdateTest(test);
    if (run) run();
  });
  return done ? sendOk(r) : sendError(r, "503 Service Unavailable", kBusy);
}

esp_err_t WebInterface::places(httpd_req_t* r) {
  if (!authorized(r)) return ESP_OK;
  JsonDocument doc;
  if (!readJson(r, doc)) return ESP_FAIL;
  const std::string text = ui::plain(doc["text"] | "");
  if (text.size() < 2 || text.size() > 40) return sendError(r, "400 Bad Request", "Please enter 2 to 40 letters.");
  struct Result {
    bool card = false;
    std::vector<map_layer::Found> found;
  };
  auto result = std::make_shared<Result>();
  if (!onMain([text, result] {
        result->card = map_layer::canFind();
        result->found.resize(6);
        result->found.resize(map_layer::find(text.c_str(), result->found.data(), 6));
      })) {
    return sendError(r, "503 Service Unavailable", kBusy);
  }
  if (!result->card) return sendError(r, "404 Not Found", "Places can be found only with the SD card.");
  doc.clear();
  JsonArray out = doc["list"].to<JsonArray>();
  for (const auto& f : result->found) {
    JsonObject o = out.add<JsonObject>();
    o["title"] = f.title;
    o["detail"] = f.detail;
    o["lat"] = f.lat;
    o["lon"] = f.lon;
  }
  addHeaders(r);
  httpd_resp_set_type(r, "application/json");
  ChunkWriter writer(r);
  serializeJson(doc, writer);
  writer.flush();
  return httpd_resp_send_chunk(r, nullptr, 0);
}

esp_err_t WebInterface::searchStart(httpd_req_t* r) {
  if (!authorized(r)) return ESP_OK;
  JsonDocument doc;
  if (!readJson(r, doc)) return ESP_FAIL;
  auto lookups = flight_search::lookupsFor(doc["text"] | "");
  if (lookups.empty()) {
    return sendError(r, "400 Bad Request", "Please enter a flight like LH123 or an aircraft like D-AIUJ.");
  }
  adsb_.lookUp(AdsbClient::Web, std::move(lookups));
  return sendOk(r);
}

esp_err_t WebInterface::searchResult(httpd_req_t* r) {
  if (!authorized(r)) return ESP_OK;
  const auto result = adsb_.lookupResult(AdsbClient::Web);
  JsonDocument doc;
  doc["running"] = result.running;
  doc["failed"] = result.failed;
  JsonArray out = doc["list"].to<JsonArray>();
  for (const auto& a : result.found) {
    JsonObject o = out.add<JsonObject>();
    o["hex"] = a.hex;
    o["callsign"] = a.callsign;
    o["registration"] = a.registration;
    o["type"] = a.type;
    o["ground"] = bool(a.onGround);
    if (a.hasAltitude) o["altitude"] = a.altitudeFt;
  }
  addHeaders(r);
  httpd_resp_set_type(r, "application/json");
  ChunkWriter writer(r);
  serializeJson(doc, writer);
  writer.flush();
  return httpd_resp_send_chunk(r, nullptr, 0);
}

esp_err_t WebInterface::searchShow(httpd_req_t* r) {
  if (!authorized(r)) return ESP_OK;
  JsonDocument doc;
  if (!readJson(r, doc)) return ESP_FAIL;
  const char* hex = doc["hex"] | "";
  const auto result = adsb_.lookupResult(AdsbClient::Web);
  for (const auto& a : result.found) {
    if (strcmp(a.hex, hex)) continue;
    const uint32_t received = result.receivedMs;
    const bool done = onMain([a, received] {
      view::follow(a, received);
      ui::home();
    });
    return done ? sendOk(r) : sendError(r, "503 Service Unavailable", kBusy);
  }
  return sendError(r, "404 Not Found", "Please search again.");
}
