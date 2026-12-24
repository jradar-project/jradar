// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// The reader for the SD card against images made with mkfs.fat and mcopy.
// Usage: test_fat FOLDER, with card.img and the files that were copied into it.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

#include "card/fat.hpp"

static int failures = 0;
#define CHECK(x) ((x) ? void() : (++failures, void(printf("FAILED line %d: %s\n", __LINE__, #x))))

struct Image : card::Device {
  const std::string& data;
  uint32_t reads = 0, failFrom = UINT32_MAX;
  explicit Image(const std::string& d) : data(d) {}
  bool readSector(uint32_t s, void* out) override {
    if (++reads > failFrom || (size_t(s) + 1) * 512 > data.size()) return false;
    memcpy(out, data.data() + size_t(s) * 512, 512);
    return true;
  }
};

static std::string load(const std::string& path) {
  std::ifstream f(path, std::ios::binary | std::ios::ate);
  std::string s(size_t(f.tellg()), 0);
  f.seekg(0);
  f.read(&s[0], std::streamsize(s.size()));
  return s;
}

int main(int argc, char** argv) {
  for (int i = 1; i < argc; ++i) {
    const std::string dir = argv[i];
    const std::string content = load(dir + "/card.img");
    Image image(content);
    card::Fat fat;
    CHECK(fat.open(image) == card::Fat::Result::Ok);
    for (const char* name : {"airports.bin", "map.bin", "small.bin"}) {
      const std::string expected = load(dir + "/../" + name);
      card::FatFile file;
      image.reads = 0;
      CHECK(file.open(fat, name) && file.size() == expected.size() && !expected.empty());
      const uint32_t openReads = image.reads;
      if (dir.find("pieces") != std::string::npos && expected.size() > 1000) CHECK(file.pieces() > 1);
      std::vector<char> buffer(3000);
      srand(1);
      uint32_t worst = 0;
      for (int k = 0; k < 3000; ++k) {
        const uint32_t at = uint32_t(rand()) % expected.size(), n = 1 + uint32_t(rand()) % 2999;
        image.reads = 0;
        CHECK(file.read(at, buffer.data(), n));
        worst = std::max(worst, image.reads);
        std::string want = expected.substr(at, n);
        want.resize(n, 0);
        CHECK(!memcmp(want.data(), buffer.data(), n));
        if (failures > 5) return 1;
      }
      CHECK(!file.read(uint32_t(expected.size()), buffer.data(), 1));
      printf("  %s %s: %d pieces, %u sectors to open, at most %u for one access\n", dir.c_str() + dir.rfind('/') + 1,
             name, file.pieces(), openReads, worst);
    }
    card::FatFile file;
    CHECK(!file.open(fat, "missing.bin") && !file.open(fat, "folder"));
    const std::string map = load(dir + "/../map.bin");
    // A card that is pulled out at any moment must not lead to wrong data.
    for (uint32_t n = 0; n < 40; ++n) {
      Image broken(content);
      broken.failFrom = n;
      card::Fat f;
      card::FatFile x;
      char c[600];
      if (f.open(broken) == card::Fat::Result::Ok && x.open(f, "map.bin") && x.read(100000, c, sizeof(c))) {
        CHECK(!memcmp(c, map.data() + 100000, sizeof(c)));
      }
    }
  }
  // Other formats and damaged data.
  struct Fixed : card::Device {
    uint8_t data[512] = {};
    bool readSector(uint32_t, void* out) override {
      memcpy(out, data, 512);
      return true;
    }
  } fixed;
  card::Fat fat;
  CHECK(fat.open(fixed) == card::Fat::Result::WrongFormat);
  srand(2);
  for (int k = 0; k < 20000; ++k) {
    for (auto& b : fixed.data) b = uint8_t(rand());
    fixed.data[510] = 0x55;
    fixed.data[511] = 0xAA;
    fixed.data[11] = 0;
    fixed.data[12] = 2;
    if (k % 2) fixed.data[13] = 8, fixed.data[16] = 2;
    card::FatFile file;
    char c[600];
    if (fat.open(fixed) == card::Fat::Result::Ok && file.open(fat, "map.bin")) file.read(0, c, sizeof(c));
  }
  printf(failures ? "%d FAILED\n" : "fat tests passed\n", failures);
  return failures != 0;
}
