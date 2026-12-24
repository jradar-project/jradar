// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// Reads files in the main folder of a card with FAT32 or FAT16. No writing, no
// buffer for each file: the usual library needs more memory than the device can
// spare. No Arduino code, tested on the PC.
#pragma once

#include "card/source.hpp"

namespace card {

// The card itself: sectors of 512 bytes.
class Device {
 public:
  virtual ~Device() = default;
  virtual bool readSector(uint32_t sector, void* out) = 0;
};

class Fat {
 public:
  enum class Result : uint8_t { Ok, NoCard, WrongFormat };  // the last one: exFAT, for example

  Result open(Device& d) {
    device_ = &d;
    ready_ = false;
    uint8_t s[512];
    if (!d.readSector(0, s)) return Result::NoCard;
    uint32_t start = 0;
    if (!parse(s, 0)) {
      // Not a file system: look for the first partition with one.
      if (s[510] != 0x55 || s[511] != 0xAA) return Result::WrongFormat;
      for (int i = 0; i < 4 && !ready_; ++i) {
        uint8_t table[64];
        memcpy(table, s + 446, sizeof(table));
        start = get32(table + 16 * i + 8);
        if (!table[16 * i + 4] || !start) continue;
        uint8_t boot[512];
        if (!d.readSector(start, boot)) return Result::NoCard;
        parse(boot, start);
      }
    }
    return ready_ ? Result::Ok : Result::WrongFormat;
  }

 private:
  friend class FatFile;

  static uint32_t get16(const uint8_t* p) { return p[0] | p[1] << 8; }
  static uint32_t get32(const uint8_t* p) { return get16(p) | get16(p + 2) << 16; }

  bool parse(const uint8_t* s, uint32_t start) {
    if (s[510] != 0x55 || s[511] != 0xAA || get16(s + 11) != 512) return false;
    perCluster_ = s[13];
    const uint32_t reserved = get16(s + 14), fats = s[16], entries = get16(s + 17);
    const uint32_t total = get16(s + 19) ? get16(s + 19) : get32(s + 32);
    const uint32_t fatSize = get16(s + 22) ? get16(s + 22) : get32(s + 36);
    if (!perCluster_ || (perCluster_ & (perCluster_ - 1)) || !reserved || !fats || fats > 2 || !fatSize) {
      return false;
    }
    fat_ = start + reserved;
    rootSectors_ = (entries * 32 + 511) / 512;
    root_ = fat_ + fats * fatSize;
    data_ = root_ + rootSectors_;
    const uint32_t before = data_ - start;
    if (total <= before) return false;
    clusters_ = (total - before) / perCluster_;
    if (clusters_ < 4085) return false;  // FAT12
    wide_ = clusters_ >= 65525;
    rootCluster_ = wide_ ? get32(s + 44) : 0;
    ready_ = true;
    return true;
  }

  // The cluster after this one, 0 at the end or on an error. "s" keeps the
  // sector with number "loaded".
  uint32_t next(uint32_t cluster, uint8_t* s, uint32_t& loaded) const {
    const uint32_t at = cluster * (wide_ ? 4 : 2), sector = fat_ + at / 512;
    if (sector != loaded) {
      loaded = 0;
      if (!device_->readSector(sector, s)) return 0;
      loaded = sector;
    }
    const uint32_t n = wide_ ? get32(s + at % 512) & 0x0FFFFFFF : get16(s + at % 512);
    return valid(n) ? n : 0;
  }
  bool valid(uint32_t cluster) const { return cluster >= 2 && cluster < clusters_ + 2; }
  uint32_t sectorOf(uint32_t cluster) const { return data_ + (cluster - 2) * perCluster_; }

  Device* device_ = nullptr;
  uint32_t fat_ = 0, root_ = 0, rootSectors_ = 0, data_ = 0, clusters_ = 0, rootCluster_ = 0;
  uint8_t perCluster_ = 0;
  bool wide_ = false, ready_ = false;  // wide: FAT32
};

class FatFile : public Source {
 public:
  // "name" like in the folder, at most 8 + 3 characters: "airports.bin".
  bool open(const Fat& fat, const char* name) {
    fat_ = &fat;
    size_ = 0;
    runs_ = 0;
    if (!fat.ready_) return false;
    char wanted[11];
    shortName(name, wanted);
    uint8_t s[512];
    uint32_t first = 0;
    if (!find(wanted, s, first) || !fat.valid(first)) return false;
    // Files copied to an empty card are in one piece. Otherwise remember the
    // pieces; what does not fit is searched when reading.
    uint32_t loaded = 0, cluster = first;
    const uint32_t bytes = fat.perCluster_ * 512u;
    const uint32_t needed = size_ / bytes + (size_ % bytes != 0);
    run_[0] = {0, first};
    runs_ = 1;
    for (uint32_t i = 1; i < needed; ++i) {
      const uint32_t n = fat.next(cluster, s, loaded);
      if (!n) {  // damaged
        size_ = 0;
        return false;
      }
      if (n != cluster + 1) {
        if (runs_ == kMaxRuns) break;
        run_[runs_++] = {i, n};
      }
      cluster = n;
    }
    // Number of clusters that the pieces describe.
    known_ = runs_ < kMaxRuns ? needed : run_[runs_ - 1].index + 1;
    return size_ > 0;
  }

  uint32_t size() const { return size_; }
  int pieces() const { return runs_; }  // 8: or more

  // Bytes behind the end are 0, because readers ask for whole sectors.
  bool read(uint32_t offset, void* out, size_t size) override {
    auto* p = static_cast<uint8_t*>(out);
    if (offset >= size_) return false;
    while (size) {
      if (offset >= size_) {
        memset(p, 0, size);
        return true;
      }
      const uint32_t sector = locate(offset);
      if (!sector) return false;
      const size_t at = offset % 512;
      size_t n = size < 512 - at ? size : 512 - at;
      if (n == 512) {
        if (!fat_->device_->readSector(sector, p)) return false;
      } else {
        uint8_t s[512];
        if (!fat_->device_->readSector(sector, s)) return false;
        memcpy(p, s + at, n);
      }
      if (n > size_ - offset) memset(p + (size_ - offset), 0, n - (size_ - offset));
      p += n;
      offset += uint32_t(n);
      size -= n;
    }
    return true;
  }

 private:
  static constexpr int kMaxRuns = 8;
  struct Run {
    uint32_t index, cluster;  // from this cluster of the file on
  };

  static void shortName(const char* in, char* out) {
    memset(out, ' ', 11);
    int n = 0;
    for (; *in; ++in) {
      if (*in == '.') {
        n = 8;
      } else if (n < 11) {
        out[n++] = *in >= 'a' && *in <= 'z' ? char(*in - 32) : *in;
      }
    }
  }

  // Looks through the main folder.
  bool find(const char* wanted, uint8_t* s, uint32_t& first) {
    const Fat& f = *fat_;
    uint32_t cluster = f.rootCluster_;
    for (uint32_t steps = 0; steps < 1000; ++steps) {
      const uint32_t start = f.wide_ ? f.sectorOf(cluster) : f.root_;
      const uint32_t count = f.wide_ ? f.perCluster_ : f.rootSectors_;
      for (uint32_t k = 0; k < count; ++k) {
        if (!f.device_->readSector(start + k, s)) return false;
        for (int e = 0; e < 512; e += 32) {
          const uint8_t* entry = s + e;
          if (!entry[0]) return false;                             // the end
          if (entry[0] == 0xE5 || (entry[11] & 0x18)) continue;    // deleted, folder, label
          if (memcmp(entry, wanted, 11)) continue;
          first = (f.wide_ ? Fat::get16(entry + 20) << 16 : 0) | Fat::get16(entry + 26);
          size_ = Fat::get32(entry + 28);
          return true;
        }
      }
      if (!f.wide_) return false;
      uint32_t loaded = 0;
      cluster = f.next(cluster, s, loaded);
      if (!cluster) return false;
    }
    return false;
  }

  uint32_t locate(uint32_t offset) const {
    const uint32_t bytes = fat_->perCluster_ * 512u, index = offset / bytes;
    int r = runs_ - 1;
    while (r > 0 && run_[r].index > index) --r;
    uint32_t cluster;
    if (index < known_) {
      cluster = run_[r].cluster + (index - run_[r].index);
    } else {
      uint8_t s[512];
      uint32_t loaded = 0;
      cluster = run_[r].cluster;
      for (uint32_t i = run_[r].index; i < index; ++i) {
        cluster = fat_->next(cluster, s, loaded);
        if (!cluster) return 0;
      }
    }
    return fat_->valid(cluster) ? fat_->sectorOf(cluster) + offset % bytes / 512 : 0;
  }

  const Fat* fat_ = nullptr;
  uint32_t size_ = 0, known_ = 0;
  Run run_[kMaxRuns];
  int runs_ = 0;
};

}  // namespace card
