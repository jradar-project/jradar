// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
#include "board/sd_card.hpp"

#include <Arduino.h>
#include <SPI.h>
#include <diskio.h>
#include <driver/gpio.h>
#include <esp_rom_crc.h>
#include <sd_diskio.h>

#include "card/fat.hpp"
#include "update/release.hpp"
#include "version.hpp"

namespace sd_card {
namespace {

constexpr int kCs = 5, kClock = 18, kMiso = 19, kMosi = 23;
constexpr uint32_t kSpeeds[] = {20000000, 10000000, 4000000};
constexpr uint8_t kNoDrive = 0xFF;

struct Info {
  const char* name;
  const char* magic;
};
constexpr Info kInfo[kFiles] = {
    {"airports.bin", "CYDP"}, {"cities.bin", "CYDP"},   {"map.bin", "CYDM"},
    {"layout.bin", "CYDG"},   {"routes.bin", "CYDR"},
};

SPIClass spi(VSPI);  // the display has the other bus
uint8_t driveNumber = kNoDrive;
State now = State::None;
uint32_t speed = 0;

// Only the driver of the library is used, not its file system.
class Device : public card::Device {
 public:
  bool readSector(uint32_t sector, void* out) override {
    // A missing card costs a long timeout: ask only once.
    if (driveNumber == kNoDrive || now == State::Lost) return false;
    if (sd_read_raw(driveNumber, static_cast<uint8_t*>(out), sector)) return true;
    now = State::Lost;
    Serial.printf("sd: reading sector %u failed\n", (unsigned)sector);
    return false;
  }
} device;

card::Fat fat;
card::FatFile files[kFiles];
uint32_t dates[kFiles];  // 0: not there

bool connect() {
  for (uint32_t hz : kSpeeds) {
    driveNumber = sdcard_init(kCs, &spi, hz);
    if (driveNumber == kNoDrive) return false;
    uint8_t sector[512];
    if (!(disk_initialize(driveNumber) & STA_NOINIT) && sd_read_raw(driveNumber, sector, 0)) {
      speed = hz;
      return true;
    }
    const bool found = sdcard_type(driveNumber) != CARD_NONE && sdcard_type(driveNumber) != CARD_UNKNOWN;
    sdcard_uninit(driveNumber);
    driveNumber = kNoDrive;
    if (!found) return false;  // slower does not help
  }
  return false;
}

// The files that belong to the running version. After an update they have names of their own, and
// the list of the version tells them; files copied by hand have their normal names.
void findNames(std::string (&names)[kFiles]) {
  for (int i = 0; i < kFiles; ++i) names[i] = kInfo[i].name;
  card::FatFile list;
  if (!kRelease || !list.open(fat, update::listName(kRelease).c_str()) || list.size() > update::kMaxListSize) return;
  std::string text(list.size(), 0);
  update::Release r;
  if (!list.read(0, &text[0], text.size()) || update::parse(text.data(), text.size(), r) != update::Result::Ok) return;
  for (const auto& item : r.files) {
    for (int i = 0; i < kFiles; ++i) {
      if (item.name == kInfo[i].name) names[i] = update::cardName(item);
    }
  }
}

}  // namespace

void begin() {
  const uint32_t start = millis();
  if (driveNumber != kNoDrive) sdcard_uninit(driveNumber);
  driveNumber = kNoDrive;
  now = State::None;
  memset(dates, 0, sizeof(dates));
  spi.begin(kClock, kMiso, kMosi, kCs);
  gpio_pullup_en(gpio_num_t(kMiso));  // an empty slot answers with ones
  if (connect()) {
    now = State::Ready;
    const auto result = fat.open(device);
    if (result == card::Fat::Result::WrongFormat) now = State::WrongFormat;
    std::string names[kFiles];
    if (now == State::Ready) findNames(names);
    for (int i = 0; now == State::Ready && i < kFiles; ++i) {
      card::Header h;
      if (files[i].open(fat, names[i].c_str()) && files[i].read(0, &h, sizeof(h)) &&
          !memcmp(h.magic, kInfo[i].magic, 4) && h.version == 1) {
        dates[i] = h.date;
      }
    }
  }
  if (now == State::None) spi.end();
  int found = 0;
  for (uint32_t d : dates) found += d != 0;
  Serial.printf("sd: state %d, %u MB, %u MHz, %d of %d files, %ums\n", int(now), (unsigned)sizeMb(),
                (unsigned)(speed / 1000000), found, int(kFiles), (unsigned)(millis() - start));
}

State state() { return now; }
uint8_t drive() { return driveNumber; }
uint32_t sizeMb() { return driveNumber == kNoDrive ? 0 : sdcard_num_sectors(driveNumber) / 2048; }
bool has(File f) { return now == State::Ready && dates[f]; }
uint32_t date(File f) { return dates[f]; }
const char* fileName(File f) { return kInfo[f].name; }
card::Source& file(File f) { return files[f]; }

#if CYD_DEBUG
void pretend(State s) {
  now = s;
  memset(dates, 0, sizeof(dates));
}

bool readTest(const char* name, const std::function<bool(card::Source&)>& use) {
  card::FatFile f;
  return now == State::Ready && f.open(fat, name) && use(f);
}

void speedTest() {
  uint8_t buffer[512];
  for (int i = 0; i < kFiles; ++i) {
    if (!has(File(i))) continue;
    const uint32_t sectors = files[i].size() / 512;
    uint32_t start = micros(), worst = 0;
    constexpr int kCount = 200;
    for (uint32_t k = 0; k < kCount; ++k) files[i].read(k % sectors * 512, buffer, 512);
    const uint32_t row = (micros() - start) / kCount;
    start = micros();
    for (int k = 0; k < kCount; ++k) {
      const uint32_t t = micros();
      files[i].read(esp_random() % sectors * 512, buffer, 512);
      worst = std::max<uint32_t>(worst, micros() - t);
    }
    Serial.printf("sd: %s %d pieces, sector in a row %uus, anywhere %uus, slowest %uus\n",
                  kInfo[i].name, files[i].pieces(), (unsigned)row,
                  (unsigned)((micros() - start) / kCount), (unsigned)worst);
  }
}

void checkFiles() {
  uint8_t buffer[512];
  for (int i = 0; i < kFiles; ++i) {
    if (!has(File(i))) continue;
    card::Header h;
    files[i].read(0, &h, sizeof(h));
    uint32_t crc = 0;
    bool ok = true;
    for (uint32_t at = h.size; ok && at < files[i].size();) {
      const uint32_t n = std::min<uint32_t>(512 - at % 512, files[i].size() - at);
      ok = files[i].read(at, buffer, n);
      crc = esp_rom_crc32_le(crc, buffer, n);
      at += n;
      if (at / 512 % 256 == 0) delay(1);
    }
    Serial.printf("sd: %s %s\n", kInfo[i].name, !ok ? "not readable" : crc == h.crc ? "ok" : "WRONG");
  }
}
#endif

}  // namespace sd_card
