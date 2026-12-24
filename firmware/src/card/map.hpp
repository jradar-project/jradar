// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// Lines of the map from the card: coasts, lakes, rivers, borders.
// Format: docs/CARD_FORMAT.md. No Arduino code, tested on the PC.
#pragma once

#include <algorithm>
#include <cmath>

#include "card/source.hpp"

namespace card {

enum class LineKind : uint8_t { Coast, Lake, River, Border };

class Map {
 public:
  bool open(Source& s) {
    in_.attach(&s);
    Header h;
    ready_ = card::open(in_, "CYDM", h);
    for (int i = 0; ready_ && i < kLevels; ++i) {
      index_[i] = {h.fields[4 * i], h.fields[4 * i + 1]};
      data_[i] = {h.fields[4 * i + 2], h.fields[4 * i + 3]};
      const uint32_t size = 1 << i;
      ready_ = index_[i].count == (360 / size) * (180 / size) + 1;
    }
    return ready_;
  }

  // Calls use(kind, importance, x0, y0, x1, y1) for the segments near the
  // center, in nautical miles to the east and north. Only a rough selection:
  // clip them. Water is on the left side of coasts and lake shores.
  template <class Use>
  bool lines(float lat, float lon, float halfWidthNm, float halfHeightNm, Use use) {
    if (!ready_) return false;
    const int level = halfHeightNm > 60 ? 2 : halfHeightNm > 28 ? 1 : 0;
    const int size = 1 << level, columns = 360 / size, rows = 180 / size;
    const float widest = std::min(88.0f, std::fabs(lat) + halfHeightNm / 60);
    const float dLon = std::min(179.0f, halfWidthNm / 60 / std::cos(widest * kRad));
    const float dLat = halfHeightNm / 60;
    const int row0 = std::max(0, int(std::floor((lat - dLat + 90) / size)));
    const int row1 = std::min(rows - 1, int(std::floor((lat + dLat + 90) / size)));
    const int col0 = int(std::floor((lon - dLon + 180) / size));
    const int col1 = std::min(col0 + columns - 1, int(std::floor((lon + dLon + 180) / size)));
    for (int row = row0; row <= row1; ++row) {
      for (int col = col0; col <= col1; ++col) {
        const uint32_t tile = row * columns + (col % columns + columns) % columns;
        uint32_t range[2];
        if (!in_.read(index_[level].offset + tile * 4, range, 8)) return false;
        const float west = col * size - 180, south = row * size - 90;
        for (uint32_t at = range[0]; at < range[1];) {
          struct { uint8_t kind, count; uint16_t unused; } head;
          if (!in_.read(data_[level].offset + at, &head, 4) || head.count < 2) return false;
          at += 4;
          float x0 = 0, y0 = 0;
          for (int i = 0; i < head.count; ++i, at += 4) {
            uint16_t p[2];
            if (!in_.read(data_[level].offset + at, p, 4)) return false;
            const float plat = south + p[1] * size / 65535.0f, plon = west + p[0] * size / 65535.0f;
            // Good enough for a background: at 100 NM the error is about 1 %.
            const float y = (plat - lat) * 60, x = (plon - lon) * 60 * std::cos((plat + lat) / 2 * kRad);
            if (i && std::max(x0, x) >= -halfWidthNm && std::min(x0, x) <= halfWidthNm &&
                std::max(y0, y) >= -halfHeightNm && std::min(y0, y) <= halfHeightNm) {
              use(LineKind(head.kind & 15), head.kind >> 4, x0, y0, x, y);
            }
            x0 = x;
            y0 = y;
          }
        }
      }
    }
    return true;
  }

 private:
  static constexpr int kLevels = 3;
  static constexpr float kRad = 0.0174533f;
  Cached in_;
  Section index_[kLevels], data_[kLevels];
  bool ready_ = false;
};

}  // namespace card
