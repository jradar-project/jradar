// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// Cities and airports from the card: by position, by code and by name.
// Format: docs/CARD_FORMAT.md. No Arduino code, tested on the PC.
#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>

#include "card/source.hpp"

namespace card {

struct Place {
  int32_t lat5, lon5;  // degrees * 100000
  uint32_t text;
  int32_t value;       // population, or elevation in ft
  char code1[4];       // ICAO, not terminated
  char code2[3];       // IATA, or the country of a city
  uint8_t rank;        // importance: by population, or by size and number of routes
  uint32_t firstRunway;
  uint16_t runways;
  uint16_t size;       // airports: 3 large, 2 medium, 1 small
  float lat() const { return lat5 / 1e5f; }
  float lon() const { return lon5 / 1e5f; }
};
static_assert(sizeof(Place) == 32, "file format");

struct Runway {
  int32_t lat5[2], lon5[2];  // both ends, stored as lat, lon, lat, lon
  uint16_t lengthFt;
  uint8_t widthFt;  // 0: unknown
  bool estimated;  // direction and length are right, the place is approximate
  char name[2][4];
};

struct Match {
  uint32_t id = 0;
  // 0: code, 1: whole name, 2: begins with the text, 3: a later word begins with
  // it, 4: contains it
  uint8_t kind = 255;
  uint8_t rank = 0;
  bool better(const Match& o) const { return kind != o.kind ? kind < o.kind : rank > o.rank; }
};

// Capital letters, digits and single spaces.
inline void normalize(const char* in, char* out, size_t size) {
  size_t n = 0;
  for (; *in && n + 1 < size; ++in) {
    const unsigned char c = *in;
    if (isalnum(c) && c < 128) {
      out[n++] = char(toupper(c));
    } else if (n && out[n - 1] != ' ') {
      out[n++] = ' ';
    }
  }
  while (n && out[n - 1] == ' ') --n;
  out[n] = 0;
}

class Places {
 public:
  bool open(Source& s) {
    ready_ = false;
    in_.attach(&s);
    texts_.attach(&s);
    Header h;
    if (!card::open(in_, "CYDP", h)) return false;
    airports_ = h.fields[0] == 1;
    Section* const sections[] = {&grid_, &records_, &keys_, &text_, &runways_};
    for (int i = 0; i < 5; ++i) *sections[i] = {h.fields[1 + 2 * i], h.fields[2 + 2 * i]};
    ready_ = grid_.count == 180 * 360 + 1;
    return ready_;
  }
  bool ready() const { return ready_; }
  uint32_t count() const { return records_.count; }

  bool get(uint32_t id, Place& p) {
    return ready_ && id < records_.count && in_.read(records_.offset + id * sizeof(Place), &p, sizeof(p));
  }
  // Name, and for airports the city.
  void names(const Place& p, char* name, size_t nameSize, char* city = nullptr, size_t citySize = 0) {
    const uint32_t next = readText(texts_, text_.offset + p.text, name, nameSize);
    if (city && airports_) readText(texts_, next, city, citySize);
  }
  bool runway(const Place& p, uint32_t i, Runway& r) {
    uint8_t raw[28];
    if (i >= p.runways || !in_.read(runways_.offset + (p.firstRunway + i) * sizeof(raw), raw, sizeof(raw))) {
      return false;
    }
    int32_t ends[4];
    memcpy(ends, raw, 16);
    r.lat5[0] = ends[0];
    r.lon5[0] = ends[1];
    r.lat5[1] = ends[2];
    r.lon5[1] = ends[3];
    memcpy(&r.lengthFt, raw + 16, 2);
    r.estimated = raw[18];
    r.widthFt = raw[25];
    for (int e = 0; e < 2; ++e) {
      memcpy(r.name[e], raw + 19 + 3 * e, 3);
      r.name[e][3] = 0;
    }
    return true;
  }

  // Calls use(id, place) for everything in the rectangle around the center.
  // Distances in nautical miles. Returns false after a reading error.
  template <class Use>
  bool inView(float lat, float lon, float halfWidthNm, float halfHeightNm, uint8_t minRank, Use use) {
    if (!ready_) return false;
    const float south = std::max(-90.0f, lat - halfHeightNm / 60), north = std::min(90.0f, lat + halfHeightNm / 60);
    const float widest = std::max(std::fabs(south), std::fabs(north));
    const float c = std::cos(std::min(widest, 89.0f) * 0.0174533f);
    const float dLon = std::min(180.0f, halfWidthNm / 60 / c);
    const int row0 = cellRow(south), row1 = cellRow(north);
    const int col0 = int(std::floor(lon - dLon + 180)), col1 = std::min(col0 + 359, int(std::floor(lon + dLon + 180)));
    for (int row = row0; row <= row1; ++row) {
      // One range of columns, or two across the date line.
      for (int part = -1; part <= 1; ++part) {
        const int from = std::max(col0, part * 360), to = std::min(col1, part * 360 + 359);
        if (from > to) continue;
        uint32_t first, last;
        const uint32_t cell = row * 360 + from - part * 360;
        if (!in_.read(grid_.offset + cell * 4, &first, 4) ||
            !in_.read(grid_.offset + (cell + to - from + 1) * 4, &last, 4)) {
          return false;
        }
        for (uint32_t id = first; id < last; ++id) {
          Place p;
          if (!get(id, p)) return false;
          if (p.rank < minRank) continue;
          float x = p.lon() - lon;
          if (x > 180) x -= 360;
          if (x < -180) x += 360;
          if (std::fabs(p.lat() - lat) * 60 <= halfHeightNm &&
              std::fabs(x) * 60 * std::cos(p.lat() * 0.0174533f) <= halfWidthNm) {
            use(id, p);
          }
        }
      }
    }
    return true;
  }

  // The most important places in the rectangle around the center, the largest
  // first. Within a cell they are sorted by importance: only the first are read.
  int largest(float lat, float lon, float halfWidthNm, float halfHeightNm, Place* out, int max) {
    if (!ready_ || max < 1) return 0;
    int found = 0;
    const int row0 = cellRow(std::max(-90.0f, lat - halfHeightNm / 60));
    const int row1 = cellRow(std::min(90.0f, lat + halfHeightNm / 60));
    const float widest = std::min(89.0f, std::fabs(lat) + halfHeightNm / 60);
    const float dLon = std::min(179.0f, halfWidthNm / 60 / std::cos(widest * 0.0174533f));
    const int col0 = int(std::floor(lon - dLon + 180)), col1 = int(std::floor(lon + dLon + 180));
    for (int row = row0; row <= row1; ++row) {
      for (int col = col0; col <= col1; ++col) {
        uint32_t range[2];
        // Through the other buffer, so that both keep their sector.
        if (!texts_.read(grid_.offset + (row * 360 + (col + 360) % 360) * 4, range, 8)) return found;
        for (uint32_t id = range[0]; id < range[1]; ++id) {
          Place p;
          if (!get(id, p)) return found;
          if (found == max && p.rank < out[max - 1].rank) break;
          float x = p.lon() - lon;
          if (x > 180) x -= 360;
          if (x < -180) x += 360;
          if (std::fabs(p.lat() - lat) * 60 > halfHeightNm ||
              std::fabs(x) * 60 * std::cos(p.lat() * 0.0174533f) > halfWidthNm) {
            continue;
          }
          auto larger = [](const Place& a, const Place& b) {
            return a.rank != b.rank ? a.rank > b.rank : a.value > b.value;
          };
          if (found == max && !larger(p, out[max - 1])) continue;
          int i = found < max ? found++ : max - 1;
          for (; i > 0 && larger(p, out[i - 1]); --i) out[i] = out[i - 1];
          out[i] = p;
        }
      }
    }
    return found;
  }

  // Best matches first, see Match. Returns the number of results.
  int search(const char* text, Match* out, int max) {
    char q[32];
    normalize(text, q, sizeof(q));
    const size_t n = strlen(q), inKey = std::min(n, size_t(kKey));
    if (!ready_ || n == 0) return 0;
    int found = 0;
    Key k;
    const uint32_t start = lowerBound(keys_.count, [&](uint32_t i) {
      return readKey(i, k) && memcmp(k.text, q, inKey) < 0;
    });
    for (uint32_t i = start; i < keys_.count; ++i) {
      if (!readKey(i, k) || memcmp(k.text, q, inKey) != 0) break;
      Match m;
      m.id = k.id;
      m.rank = k.rank;
      const bool whole = n < kKey && k.text[n] == 0;
      // In the file: 0 code, 1 name, 2 later word, 3 other name of the place.
      // Airports are also found by their city: there a whole name means nothing.
      m.kind = k.kind == 0   ? (whole ? 0 : 2)
               : k.kind == 1 ? (whole && !airports_ ? 1 : 2)
               : k.kind == 3 ? (whole ? 1 : 3)
                             : 3;
      if (found == max && !m.better(out[max - 1])) continue;
      if (n > kKey && !nameContains(k.id, q)) continue;
      found = insert(out, found, max, m);
    }
    return found;
  }

  // Names that contain the text somewhere. Reads the whole table, so it works in
  // steps: call with next = 0 until it returns false.
  bool searchInside(const char* text, uint32_t& next, uint32_t steps, Match* out, int& found, int max) {
    char q[32];
    normalize(text, q, sizeof(q));
    if (!ready_ || !q[0]) return false;
    for (; steps && next < records_.count; --steps, ++next) {
      Place p;
      if (!get(next, p)) return false;
      Match m;
      m.id = next;
      m.rank = p.rank;
      m.kind = 4;
      if (found == max && !m.better(out[max - 1])) continue;
      if (contains(p, q)) found = insert(out, found, max, m);
    }
    return next < records_.count;
  }

 private:
  static constexpr size_t kKey = 10;
  struct Key {
    char text[kKey];
    uint8_t kind, rank;
    uint32_t id;
  };
  static_assert(sizeof(Key) == 16, "file format");

  static int cellRow(float lat) { return std::max(0, std::min(179, int(std::floor(lat + 90)))); }
  bool readKey(uint32_t i, Key& k) { return in_.read(keys_.offset + i * sizeof(Key), &k, sizeof(k)); }

  bool contains(const Place& p, const char* q) {
    char name[64] = "", city[48] = "", s[64];
    names(p, name, sizeof(name), city, sizeof(city));
    normalize(name, s, sizeof(s));
    if (strstr(s, q)) return true;
    normalize(city, s, sizeof(s));
    return strstr(s, q) != nullptr;
  }
  bool nameContains(uint32_t id, const char* q) {
    Place p;
    return get(id, p) && contains(p, q);
  }
  static int insert(Match* out, int found, int max, const Match& m) {
    for (int i = 0; i < found; ++i) {
      if (out[i].id != m.id) continue;
      if (!m.better(out[i])) return found;
      std::copy(out + i + 1, out + found, out + i);
      --found;
      break;
    }
    int at = found;
    while (at > 0 && m.better(out[at - 1])) --at;
    if (at >= max) return found;
    if (found < max) ++found;
    std::copy_backward(out + at, out + found - 1, out + found);
    out[at] = m;
    return found;
  }

  Cached in_, texts_;
  Section grid_, records_, keys_, text_, runways_;
  bool airports_ = false, ready_ = false;
};

}  // namespace card
