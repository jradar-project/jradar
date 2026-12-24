// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
#include "radar/client.hpp"

#include <HTTPClient.h>
#include <NetworkClientSecure.h>

#include "memory_watch.hpp"
#include "radar/parser.hpp"
#include "update/updater.hpp"

namespace {

constexpr uint32_t kMinGapMs = 1300;  // service limit: 1 request per second
constexpr uint32_t kFirstBackoffMs = 15000;
constexpr uint32_t kIncompleteRetryMs = 5000;  // server fine, transfer broken
constexpr uint32_t kMaxBackoffMs = 300000;
constexpr uint32_t kReadTimeoutMs = 8000;
constexpr uint32_t kEmergencyMs = 60000;  // between two rounds
constexpr uint32_t kConfirmMs = 20000;    // after something new

// Larger areas mean larger responses, so ask less often. Close up, movements on
// the ground are visible, and the responses are tiny.
uint32_t intervalFor(const RadarQuery& q) {
  return q.radiusNm > 80 ? 10000 : q.radiusNm < 3 ? 2500 : 5000;
}

// Reads an HTTP body, chunked or not.
class BodyReader {
 public:
  BodyReader(NetworkClient& s, bool chunked, int size)
      : s_(s), chunked_(chunked), left_(chunked ? 0 : (size < 0 ? INT32_MAX : size)) {}

  int read() {
    if (left_ == 0 && !(chunked_ && nextChunk())) return -1;
    const int c = raw();
    if (c >= 0) --left_;
    return c;
  }
  // Reads the rest, so that the connection can be used again.
  bool drain() {
    while (read() >= 0) {
    }
    return finished_ || (!chunked_ && left_ == 0);
  }

  const char* problem() const { return problem_; }
  uint32_t bytes() const { return bytes_; }

 private:
  int fail(const char* why) {
    problem_ = why;
    return -1;
  }
  int raw() {
    if (pos_ == len_) {
      const uint32_t start = millis();
      int n;
      while ((n = s_.available() ? s_.read(buf_, sizeof(buf_)) : 0) <= 0) {
        if (!s_.connected()) return fail("closed");
        if (millis() - start > kReadTimeoutMs) return fail("timeout");
        delay(2);
      }
      pos_ = 0;
      len_ = n;
      bytes_ += n;
    }
    return buf_[pos_++];
  }
  bool nextChunk() {
    if (finished_) return false;
    int c;
    if (!first_) {  // line end after the previous chunk
      raw();
      raw();
    }
    first_ = false;
    int32_t size = 0;
    bool any = false, extension = false;
    while ((c = raw()) != '\n') {
      if (c < 0) return false;
      if (c == ';') extension = true;
      if (extension || !isxdigit(c)) continue;
      if (size > 0xFFFFFF) return false;
      size = size * 16 + (isdigit(c) ? c - '0' : (c | 32) - 'a' + 10);
      any = true;
    }
    if (!any) {
      fail("chunk");
      return false;
    }
    if (size == 0) {
      raw();
      raw();
      finished_ = true;
      return false;
    }
    left_ = size;
    return true;
  }

  NetworkClient& s_;
  const bool chunked_;
  int32_t left_;
  bool first_ = true, finished_ = false;
  const char* problem_ = "json";
  uint32_t bytes_ = 0;
  uint8_t buf_[1024];
  int pos_ = 0, len_ = 0;
};

}  // namespace

struct Connection {
  NetworkClientSecure tls;
  HTTPClient http;
  uint32_t lastEnd = 0;  // of the previous request
  uint32_t backoff = 0, backoffSince = 0;

#if CYD_DEBUG
  AdsbClient* owner = nullptr;
  void note(const char* where) {
    const uint32_t free = heap_caps_get_free_size(MALLOC_CAP_8BIT);
    if (free < owner->lowestHeap) {
      owner->lowestHeap = free;
      owner->lowestAt = where;
    }
  }
#else
  void note(const char*) {}
#endif

  void close() {
    http.end();
    tls.stop();
  }
};

void AdsbClient::begin() {
  data_.allocate();
  xTaskCreatePinnedToCore(taskEntry, "adsb", 10240, this, 1, &task_, 0);
}

void AdsbClient::setQuery(const RadarQuery& q) {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    query_ = q;
    queryChanged_ = true;
  }
  if (task_) xTaskNotifyGive(task_);
}

void AdsbClient::moveQuery(const RadarQuery& q) {
  std::lock_guard<std::mutex> lock(mutex_);
  query_ = q;
}

uint32_t AdsbClient::lookUp(Channel channel, std::vector<Lookup> list) {
  uint32_t id;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    auto& l = lookups_[channel];
    l.waiting = std::move(list);
    l.result = {};
    l.result.id = id = ++lookupIds_;
    l.result.running = !l.waiting.empty();
  }
  if (task_) xTaskNotifyGive(task_);
  return id;
}

AdsbClient::LookupResult AdsbClient::lookupResult(Channel channel) {
  std::lock_guard<std::mutex> lock(mutex_);
  return lookups_[channel].result;
}

AdsbClient::Status AdsbClient::status() {
  std::lock_guard<std::mutex> lock(mutex_);
  return status_;
}

int AdsbClient::count() {
  std::lock_guard<std::mutex> lock(mutex_);
  return data_.size();
}

// One request over the shared connection. Fills only the result fields that
// describe this request.
bool AdsbClient::request(const char* path, const RadarQuery& filter,
                         AircraftList& out, Status& result) {
  Connection& c = *connection_;
  // Counted from the end: with a new connection the request itself reaches the
  // service seconds after the start, and the next one would follow too closely.
  const uint32_t since = millis() - c.lastEnd;
  if (c.lastEnd && since < kMinGapMs) delay(kMinGapMs - since);
  char url[112];
  snprintf(url, sizeof(url), "https://opendata.adsb.fi/api/%s", path);
#if CYD_DEBUG
  if (testOutage) snprintf(url, sizeof(url), "https://192.0.2.1/");
#endif
  const uint32_t start = millis();
  result.httpCode = -1;
  result.ok = false;
  result.problem = "http";
  result.problemBytes = 0;
  bool reusable = false;
  if (c.http.begin(c.tls, url)) {
    c.note("before request");
    memory_watch::During net(memory_watch::Net, c.tls.connected() ? "request" : "connect");
    result.httpCode = c.http.GET();
    c.note("after headers");
    if (result.httpCode == HTTP_CODE_OK) {
      memory_watch::mark(memory_watch::Net, "body");
      const bool chunked = c.http.header("Transfer-Encoding").equalsIgnoreCase("chunked");
      BodyReader body(c.http.getStream(), chunked, c.http.getSize());
      result.ok = parser::parse(body, filter, out);
      c.note("after body");
      reusable = body.drain();
      result.problem = body.problem();
      result.problemBytes = body.bytes();
    }
    c.http.end();
  }
  if (!reusable) c.tls.stop();
  c.lastEnd = millis();
  result.durationMs = c.lastEnd - start;
  if (result.ok) {
    c.backoff = 0;
  } else {
    // Errors count toward a block by the service: wait, whatever comes next.
    // A broken transfer of a good answer is no error for the service.
    c.backoff = c.backoff ? min(c.backoff * 2, kMaxBackoffMs)
                          : (result.httpCode == HTTP_CODE_OK ? kIncompleteRetryMs
                                                             : kFirstBackoffMs);
    c.backoffSince = millis();
  }
  return result.ok;
}

// Does one waiting lookup. Returns false if there is none.
bool AdsbClient::runLookup(AircraftList& scratch) {
  int channel = -1;
  Lookup next;
  uint32_t id = 0;
  RadarQuery filter;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    for (int i = 0; i < kChannels && channel < 0; ++i) {
      if (!lookups_[i].waiting.empty()) channel = i;
    }
    if (channel < 0) return false;
    next = lookups_[channel].waiting.front();
    id = lookups_[channel].result.id;
    filter.lat = query_.lat;  // only for the distance
    filter.lon = query_.lon;
  }
  const char* const kinds[] = {"callsign", "registration", "hex"};
  char path[40];
  snprintf(path, sizeof(path), "v2/%s/%s", kinds[next.kind], next.text);
  Status result;
  const bool ok = request(path, filter, scratch, result);

  std::lock_guard<std::mutex> lock(mutex_);
  auto& l = lookups_[channel];
  if (l.result.id != id) return true;  // replaced meanwhile
  l.waiting.erase(l.waiting.begin());
  if (!ok || !scratch.empty()) l.waiting.clear();
  if (ok) {
    l.result.found.clear();
    for (size_t i = 0; i < min<size_t>(scratch.size(), 8); ++i) {
      l.result.found.push_back(scratch.get(i));
    }
  }
  l.result.failed = !ok;
  l.result.receivedMs = millis();
  l.result.running = !l.waiting.empty();
  return true;
}

void AdsbClient::watchEmergencies(bool on) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (on == watching_) return;
  watching_ = on;
  tracker_.clear();
  nextCode_ = 0;
  confirmSoon_ = false;
  roundStart_ = millis() - kEmergencyMs;  // begin at once
}

std::vector<EmergencyTracker::Entry> AdsbClient::emergencies() {
  std::lock_guard<std::mutex> lock(mutex_);
  return tracker_.entries();
}

#if CYD_DEBUG
bool AdsbClient::testEmergency(int index) {
  std::lock_guard<std::mutex> lock(mutex_);
  int n = 0;
  for (size_t i = 0; i < data_.size(); ++i) {
    Aircraft a = data_.get(i);
    if (a.onGround || a.distanceNm < 10 || n++ != index) continue;
    a.emergencyBits = uint8_t(Emergency::General);
    parser::testSquawks.push_back(a.hex);  // also in the next answers for the radar
    AircraftList found(11);
    found.allocate();
    found.add(a);
    for (const auto& e : tracker_.entries()) found.add(e.aircraft);
    tracker_.update(Emergency::General, found, status_.receivedMs);
    tracker_.update(Emergency::General, found, status_.receivedMs);
    return true;
  }
  return false;
}
#endif

// Asks for the next code if it is time. Returns false if nothing was due.
bool AdsbClient::runEmergencyWatch(AircraftList& scratch) {
  static constexpr const char* kCodes[] = {"7700", "7600", "7500"};
  static constexpr Emergency kKinds[] = {Emergency::General, Emergency::Radio, Emergency::Hijack};
  int i;
  RadarQuery filter;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!watching_) return false;
    i = nextCode_;
    if (i == 0) {
      if (millis() - roundStart_ < (confirmSoon_ ? kConfirmMs : kEmergencyMs)) return false;
      roundStart_ = millis();
      confirmSoon_ = false;
    }
    filter.lat = query_.lat;
    filter.lon = query_.lon;
  }
  char path[16];
  snprintf(path, sizeof(path), "v2/sqk/%s", kCodes[i]);
  Status result;
  const bool ok = request(path, filter, scratch, result);
  std::lock_guard<std::mutex> lock(mutex_);
  if (!watching_) return true;
  if (ok) {
    if (tracker_.update(kKinds[i], scratch, millis())) confirmSoon_ = true;
    nextCode_ = (i + 1) % 3;
  }
  return true;
}

void AdsbClient::run() {
  static Connection connection;  // too large for the stack
  connection_ = &connection;
#if CYD_DEBUG
  connection.owner = this;
#endif
  connection.tls.useBuiltinCACertBundle();
  connection.tls.setHandshakeTimeout(10);
  connection.http.setReuse(true);
  connection.http.setUserAgent("jradar");
  connection.http.setConnectTimeout(8000);
  connection.http.setTimeout(kReadTimeoutMs);
  const char* wanted[] = {"Transfer-Encoding"};
  connection.http.collectHeaders(wanted, 1);

  AircraftList scratch(kMaxAircraft);
  scratch.allocate();
  uint32_t lastArea = 0, updateAfter = 0, updateSince = 0;

  for (;;) {
    if (!online_) {
      connection.close();
      connection.backoff = 0;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        queryChanged_ = true;  // fetch at once when online again
        for (auto& l : lookups_) {
          if (l.waiting.empty()) continue;
          l.waiting.clear();
          l.result.running = false;
          l.result.failed = true;
        }
      }
      delay(250);
      continue;
    }
    if (connection.backoff && millis() - connection.backoffSince < connection.backoff) {
      delay(100);
      continue;
    }
    if (runLookup(scratch)) continue;
    // Updates are loaded in pieces, between the requests for the radar: there is not enough memory
    // for two encrypted connections.
    if (updater::hasWork() && (updateAfter != status_.fetches || millis() - updateSince > 15000)) {
      connection.close();
      updater::work();
      updateAfter = status_.fetches;
      updateSince = millis();
      lastArea = millis() - 60000;  // the radar is next
      continue;
    }
    const bool areaFirst = millis() - lastArea >= 5000;
    if (!areaFirst && runEmergencyWatch(scratch)) continue;

    RadarQuery q;
    bool due;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      q = query_;
      due = queryChanged_ || millis() - lastArea >= intervalFor(q) || !status_.ok;
      if (due) queryChanged_ = false;
    }
    if (!due) {
      ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(100));
      continue;
    }
    lastArea = millis();
    char path[80];
    snprintf(path, sizeof(path), "v3/lat/%.4f/lon/%.4f/dist/%d", q.lat, q.lon,
             int(ceilf(q.radiusNm)));
    Status result;
    const bool ok = request(path, q, scratch, result);

    std::lock_guard<std::mutex> lock(mutex_);
    ++status_.revision;
    ++status_.fetches;
    status_.ok = ok;
    status_.httpCode = result.httpCode;
    status_.durationMs = result.durationMs;
    if (ok) {
      data_.swap(scratch);
      status_.hasData = true;
      status_.receivedMs = millis();
    } else {
      ++status_.failures;
      status_.problem = result.problem;
      status_.problemBytes = result.problemBytes;
    }
  }
}
