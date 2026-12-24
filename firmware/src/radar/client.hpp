// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// Fetches aircraft from adsb.fi in a background task.
#pragma once

#include <Arduino.h>

#include <mutex>
#include <vector>

#include "radar/aircraft.hpp"
#include "radar/aircraft_list.hpp"
#include "radar/emergency_tracker.hpp"

constexpr size_t kMaxAircraft = 250;  // the nearest ones are kept

class AdsbClient {
 public:
  struct Status {
    uint32_t revision = 0;    // changes after every fetch
    bool ok = false;          // result of the last fetch
    int httpCode = 0;         // negative: connection error
    uint32_t receivedMs = 0;  // time of the last good data
    bool hasData = false;
    uint32_t durationMs = 0;
    uint32_t fetches = 0, failures = 0;
    // Last failed transfer: reason (see BodyReader) and bytes read until then
    const char* problem = "none";
    uint32_t problemBytes = 0;
  };

  void begin();
  void setQuery(const RadarQuery& q);   // takes effect at once
  void moveQuery(const RadarQuery& q);  // used from the next regular request on

  // Worldwide lookups, one after the other until one finds something.
  struct Lookup {
    enum Kind : uint8_t { Callsign, Registration, Hex } kind = Callsign;
    char text[12] = "";
  };
  struct LookupResult {
    uint32_t id = 0;  // of the lookup this belongs to
    bool running = false;
    bool failed = false;  // no answer; otherwise an empty list means "not found"
    uint32_t receivedMs = 0;
    std::vector<Aircraft> found;
  };
  enum Channel { Search, Web, Follow, kChannels };  // independent of each other
  uint32_t lookUp(Channel channel, std::vector<Lookup> list);
  LookupResult lookupResult(Channel channel);
  void setOnline(bool online) { online_ = online; }

  Status status();
  int count();
  // Asks worldwide for the emergency codes, about once per minute.
  void watchEmergencies(bool on);
  std::vector<EmergencyTracker::Entry> emergencies();
#if CYD_DEBUG
  // Makes one received aircraft an emergency. It ends by itself, because the
  // service does not confirm it.
  bool testEmergency(int index);
  const void* listAddress() const { return data_.address(); }
  uint32_t stackLeft() const { return task_ ? uxTaskGetStackHighWaterMark(task_) : 0; }
  // Lowest free memory seen during a request, and what the task was doing.
  uint32_t lowestHeap = UINT32_MAX;
  const char* lowestAt = "";
  volatile bool testOutage = false;  // use an address that never answers
#endif
  // Calls use(aircraft, status) with the last good data, without a copy: memory
  // is too short for one. The client waits meanwhile, and "use" must not call
  // the client.
  template <class Use>
  void withData(Use use) {
    std::lock_guard<std::mutex> lock(mutex_);
    use(data_, status_);
  }

 private:
  static void taskEntry(void* self) { static_cast<AdsbClient*>(self)->run(); }
  void run();
  bool request(const char* path, const RadarQuery& filter, AircraftList& out,
               Status& result);
  bool runEmergencyWatch(AircraftList& scratch);
  bool runLookup(AircraftList& scratch);

  std::mutex mutex_;  // guards everything below
  RadarQuery query_;
  AircraftList data_{kMaxAircraft};
  Status status_;
  bool queryChanged_ = true;
  struct {
    std::vector<Lookup> waiting;
    LookupResult result;
  } lookups_[kChannels];
  uint32_t lookupIds_ = 0;
  EmergencyTracker tracker_;
  bool watching_ = false;
  int nextCode_ = 0;  // 0 to 2: within a round
  bool confirmSoon_ = false;
  uint32_t roundStart_ = 0;
  struct Connection* connection_ = nullptr;  // only used by the task
  volatile bool online_ = false;
  TaskHandle_t task_ = nullptr;
};
