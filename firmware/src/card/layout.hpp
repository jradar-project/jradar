// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// Layout of the airports from the card: taxiways, terminals, buildings, aprons,
// gates. Format: docs/CARD_FORMAT.md. No Arduino code, tested on the PC.
#pragma once

#include <algorithm>
#include <cmath>

#include "card/source.hpp"

namespace card {

enum class LayoutKind : uint8_t { Taxiway, Terminal, Building, Apron, Gate };

class Layout {
 public:
  struct Airport {
    char icao[4];  // not terminated
    int32_t lat5, lon5;
    uint16_t reachX, reachY;  // meters from this position to the farthest point
    uint32_t offset, size;
  };
  static_assert(sizeof(Airport) == 24, "file format");

  bool open(Source& s) {
    in_.attach(&s);
    Header h;
    ready_ = card::open(in_, "CYDG", h);
    if (!ready_) return false;
    rows_ = {h.fields[0], h.fields[1]};
    airports_ = {h.fields[2], h.fields[3]};
    data_ = {h.fields[4], h.fields[5]};
    ready_ = rows_.count == 181;
    return ready_;
  }

  // Calls use(kind, name, x0, y0, x1, y1) for the segments near the center, in
  // nautical miles to the east and north. A gate has both ends in the same
  // place. Only a rough selection: clip them. "wanted" has a bit for each kind.
  template <class Use>
  bool lines(float lat, float lon, float halfWidthNm, float halfHeightNm, uint8_t wanted, Use use) {
    if (!ready_) return false;
    const float metersPerLon = 111320 * std::cos(lat * 0.0174533f);
    const float w = halfWidthNm * 1852, h = halfHeightNm * 1852;
    // An airport may reach 16 km into the view.
    const int row0 = row(lat - (h + 16000) / 110574), row1 = row(lat + (h + 16000) / 110574);
    uint32_t first, last;
    if (!in_.read(rows_.offset + row0 * 4, &first, 4) ||
        !in_.read(rows_.offset + (row1 + 1) * 4, &last, 4)) {
      return false;
    }
    for (uint32_t i = first; i < last; ++i) {
      Airport a;
      if (!in_.read(airports_.offset + i * sizeof(a), &a, sizeof(a))) return false;
      const float x = (a.lon5 / 1e5f - lon) * metersPerLon, y = (a.lat5 / 1e5f - lat) * 110574;
      if (std::fabs(x) > w + a.reachX || std::fabs(y) > h + a.reachY) continue;
      if (!airport(a, x, y, w, h, wanted, use)) return false;
    }
    return true;
  }

 private:
  static int row(float lat) { return std::max(0, std::min(179, int(std::floor(lat + 90)))); }

  template <class Use>
  bool airport(const Airport& a, float cx, float cy, float w, float h, uint8_t wanted, Use use) {
    constexpr float kNm = 1.0f / 1852, kUnit = 0.25f;
    for (uint32_t at = a.offset, end = a.offset + a.size; at < end;) {
      struct {
        uint8_t kind, count;
        char name[4];
        uint16_t unused;
      } head;
      if (!in_.read(data_.offset + at, &head, sizeof(head)) || !head.count) return false;
      at += sizeof(head);
      if (!(wanted >> head.kind & 1)) {
        at += head.count * 4;
        continue;
      }
      char name[5] = "";
      memcpy(name, head.name, 4);
      float x0 = 0, y0 = 0;
      for (int k = 0; k < head.count; ++k, at += 4) {
        int16_t p[2];
        if (!in_.read(data_.offset + at, p, 4)) return false;
        const float x = cx + p[0] * kUnit, y = cy + p[1] * kUnit;
        if (k == 0) {
          x0 = x;
          y0 = y;
          if (head.count > 1) continue;
        }
        if (std::max(x0, x) >= -w && std::min(x0, x) <= w && std::max(y0, y) >= -h &&
            std::min(y0, y) <= h) {
          use(LayoutKind(head.kind), name, x0 * kNm, y0 * kNm, x * kNm, y * kNm);
        }
        x0 = x;
        y0 = y;
      }
    }
    return true;
  }

  Cached in_;
  Section rows_, airports_, data_;
  bool ready_ = false;
};

}  // namespace card
