// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// Aircraft, routes and airlines from the card. Each search reads about 20
// sectors at most. No Arduino code, tested on the PC.
#pragma once

#include "card/source.hpp"

namespace card {

class AircraftTable {
 public:
  struct Entry {
    char type[5];       // type code, may be empty
    char typeName[44];
    char serial[11];    // may be empty
    uint16_t year;      // 0: unknown
  };
  bool open(Source& s) {
    in_.attach(&s);
    Header h;
    ready_ = card::open(in_, "CYDX", h);
    if (!ready_) return false;
    entries_ = {h.fields[0], h.fields[1]};
    types_ = {h.fields[2], h.fields[3]};
    text_ = {h.fields[4], h.fields[5]};
    return true;
  }
  bool find(uint32_t address, Entry& e) {
    if (!ready_) return false;
    Record r{};
    const uint32_t i = lowerBound(entries_.count, [&](uint32_t k) {
      return record(k, r) && (r.address & 0xFFFFFF) < address;
    });
    if (i >= entries_.count || !record(i, r) || (r.address & 0xFFFFFF) != address) return false;
    e = {};
    const uint8_t year = r.address >> 24;
    e.year = year ? 1900 + year : 0;
    memcpy(e.serial, r.serial, sizeof(r.serial));
    if (r.type < types_.count) {
      struct { char code[4], kind[3], wake; uint32_t text; } t;
      if (!in_.read(types_.offset + r.type * sizeof(t), &t, sizeof(t))) return false;
      memcpy(e.type, t.code, 4);
      readText(in_, text_.offset + t.text, e.typeName, sizeof(e.typeName));
    }
    return true;
  }

 private:
  struct Record {
    uint32_t address;  // highest byte: year - 1900
    uint16_t type;
    char serial[10];
  };
  static_assert(sizeof(Record) == 16, "file format");
  bool record(uint32_t i, Record& r) { return in_.read(entries_.offset + i * sizeof(r), &r, sizeof(r)); }
  Cached in_;
  Section entries_, types_, text_;
  bool ready_ = false;
};

class RouteTable {
 public:
  struct Stop {
    char icao[5];
    float lat, lon;
    char name[64], city[44];
  };
  bool open(Source& s) {
    in_.attach(&s);
    Header h;
    ready_ = card::open(in_, "CYDR", h);
    if (!ready_) return false;
    entries_ = {h.fields[0], h.fields[1]};
    airports_ = {h.fields[2], h.fields[3]};
    text_ = {h.fields[4], h.fields[5]};
    return true;
  }
  // Numbers of the airports from departure to arrival, at most 4. Returns how
  // many there are, 0 if the callsign is unknown. Leading zeros do not matter.
  int find(const char* callsign, uint16_t (&stops)[4]) {
    if (!ready_) return 0;
    char key[9] = "";
    size_t n = 0, i = 0;
    for (; callsign[i] && n < 3; ++i) key[n++] = callsign[i];
    while (callsign[i] == '0' && callsign[i + 1]) ++i;
    for (; callsign[i] && n < 8; ++i) key[n++] = callsign[i];
    if (callsign[i]) return 0;
    Record r{};
    const uint32_t at = lowerBound(entries_.count, [&](uint32_t k) {
      return record(k, r) && memcmp(r.callsign, key, 8) < 0;
    });
    if (at >= entries_.count || !record(at, r) || memcmp(r.callsign, key, 8)) return 0;
    int count = 0;
    while (count < 4 && r.stops[count] != 0xFFFF) {
      stops[count] = r.stops[count];
      ++count;
    }
    return count;
  }
  bool stop(uint16_t number, Stop& s) {
    struct { char icao[4]; int32_t lat, lon; uint32_t text; } a;
    if (number >= airports_.count || !in_.read(airports_.offset + number * sizeof(a), &a, sizeof(a))) return false;
    s = {};
    memcpy(s.icao, a.icao, 4);
    s.lat = a.lat / 1e5f;
    s.lon = a.lon / 1e5f;
    readText(in_, readText(in_, text_.offset + a.text, s.name, sizeof(s.name)), s.city, sizeof(s.city));
    return true;
  }

 private:
  struct Record {
    char callsign[8];
    uint16_t stops[4];
  };
  bool record(uint32_t i, Record& r) { return in_.read(entries_.offset + i * sizeof(r), &r, sizeof(r)); }
  Cached in_;
  Section entries_, airports_, text_;
  bool ready_ = false;
};

class AirlineTable {
 public:
  bool open(Source& s) {
    in_.attach(&s);
    Header h;
    ready_ = card::open(in_, "CYDL", h);
    if (!ready_) return false;
    entries_ = {h.fields[0], h.fields[1]};
    text_ = {h.fields[2], h.fields[3]};
    return true;
  }
  // By the first three letters of a callsign.
  bool find(const char* icao, char* name, size_t nameSize, char* radio, size_t radioSize) {
    if (!ready_ || strnlen(icao, 3) < 3) return false;
    struct { char icao[4], iata[2]; uint16_t unused; uint32_t text; } a{};
    auto get = [&](uint32_t i) { return in_.read(entries_.offset + i * sizeof(a), &a, sizeof(a)); };
    const uint32_t i = lowerBound(entries_.count, [&](uint32_t k) { return get(k) && memcmp(a.icao, icao, 3) < 0; });
    if (i >= entries_.count || !get(i) || memcmp(a.icao, icao, 3)) return false;
    readText(in_, readText(in_, text_.offset + a.text, name, nameSize), radio, radioSize);
    return true;
  }

 private:
  Cached in_;
  Section entries_, text_;
  bool ready_ = false;
};

}  // namespace card
