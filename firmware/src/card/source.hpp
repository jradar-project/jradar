// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// Where the tables are read from: a file on the SD card, or on the PC in tests.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace card {

class Source {
 public:
  virtual ~Source() = default;
  virtual bool read(uint32_t offset, void* out, size_t size) = 0;
};

// Keeps one sector, because neighboring data is usually read one after another.
class Cached {
 public:
  void attach(Source* s) {
    source_ = s;
    sector_ = UINT32_MAX;
  }
  bool read(uint32_t offset, void* out, size_t size) {
    auto* p = static_cast<uint8_t*>(out);
    while (size) {
      const uint32_t sector = offset / kSize;
      if (sector != sector_) {
        if (!source_ || !source_->read(sector * kSize, buffer_, kSize)) {
          sector_ = UINT32_MAX;
          return false;
        }
        sector_ = sector;
      }
      const size_t at = offset % kSize, n = size < kSize - at ? size : kSize - at;
      memcpy(p, buffer_ + at, n);
      p += n;
      offset += n;
      size -= n;
    }
    return true;
  }

 private:
  static constexpr uint32_t kSize = 512;
  Source* source_ = nullptr;
  uint32_t sector_ = UINT32_MAX;
  uint8_t buffer_[kSize];
};

struct Section {
  uint32_t offset = 0, count = 0;
};

struct Header {
  char magic[4];
  uint16_t version, size;
  uint32_t date;  // YYYYMMDD
  uint32_t crc;
  uint32_t fields[12];
};
static_assert(sizeof(Header) == 64, "file format");

// Reads and checks the header.
inline bool open(Cached& in, const char* magic, Header& h) {
  return in.read(0, &h, sizeof(h)) && !memcmp(h.magic, magic, 4) && h.version == 1;
}

// Reads a zero terminated text and returns the offset of the next one.
inline uint32_t readText(Cached& in, uint32_t offset, char* out, size_t size) {
  size_t n = 0;
  for (char c = 1; c; ++offset) {
    if (!in.read(offset, &c, 1)) c = 0;
    if (c && n + 1 < size) out[n++] = c;
  }
  if (size) out[n] = 0;
  return offset;
}

// First index in [0, count) for which less(index) is false.
template <class Less>
uint32_t lowerBound(uint32_t count, Less less) {
  uint32_t low = 0;
  while (count) {
    const uint32_t half = count / 2;
    if (less(low + half)) {
      low += half + 1;
      count -= half + 1;
    } else {
      count = half;
    }
  }
  return low;
}

}  // namespace card
