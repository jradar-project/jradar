// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
#include "board/sd_writer.hpp"

#include <Arduino.h>
#include <psa/crypto.h>

#include <atomic>

#include "board/sd_card.hpp"

namespace sd_writer {
namespace {
std::atomic<bool> used{false};
}
bool inUse() { return used; }

bool Card::open() {
  if (fs_) return true;
  if (sd_card::state() != sd_card::State::Ready) return false;
  if (used.exchange(true)) return false;
  fs_.reset(new (std::nothrow) FATFS());  // zeros: it has pointers to buffers of its own
  if (!fs_) {
    used = false;
    return false;
  }
  root_[0] = char('0' + sd_card::drive());  // "0:"
  root_[1] = ':';
  if (f_mount(fs_.get(), root_, 1) == FR_OK) return true;
  f_mount(nullptr, root_, 0);
  fs_.reset();
  used = false;
  return false;
}

Card::~Card() {
  if (!fs_) return;
  f_mount(nullptr, root_, 0);
  fs_.reset();
  used = false;
}

void Card::path(char (&out)[40], const char* name) const { snprintf(out, sizeof(out), "%s/%s", root_, name); }

uint64_t Card::freeBytes() {
  DWORD clusters = 0;
  FATFS* fs = nullptr;
  if (!fs_ || f_getfree(root_, &clusters, &fs) != FR_OK) return 0;
  return uint64_t(clusters) * fs->csize * 512;
}

int64_t Card::size(const char* name) {
  char p[40];
  path(p, name);
  auto info = std::make_unique<FILINFO>();
  return fs_ && f_stat(p, info.get()) == FR_OK ? int64_t(info->fsize) : -1;
}

bool Card::remove(const char* name) {
  char p[40];
  path(p, name);
  if (!fs_) return false;
  const FRESULT r = f_unlink(p);
  return r == FR_OK || r == FR_NO_FILE;
}

bool Card::rename(const char* from, const char* to) {
  char a[40], b[40];
  path(a, from);
  path(b, to);
  return fs_ && f_rename(a, b) == FR_OK;
}

bool Card::read(const char* name, void* buffer, size_t bufferSize, const std::function<bool(size_t)>& use) {
  char p[40];
  path(p, name);
  std::unique_ptr<FIL> f(fs_ ? new (std::nothrow) FIL() : nullptr);
  if (!f || f_open(f.get(), p, FA_READ) != FR_OK) return false;
  bool ok = true;
  for (UINT n = 1; ok && n;) {
    ok = f_read(f.get(), buffer, bufferSize, &n) == FR_OK && (!n || use(n));
  }
  f_close(f.get());
  return ok;
}

bool Card::hash(const char* name, void* buffer, size_t bufferSize, uint8_t (&sha256)[32]) {
  psa_hash_operation_t h = PSA_HASH_OPERATION_INIT;
  size_t length = 0;
  const bool ok = psa_crypto_init() == PSA_SUCCESS && psa_hash_setup(&h, PSA_ALG_SHA_256) == PSA_SUCCESS &&
                  read(name, buffer, bufferSize, [&](size_t n) {
                    return psa_hash_update(&h, static_cast<uint8_t*>(buffer), n) == PSA_SUCCESS;
                  }) &&
                  psa_hash_finish(&h, sha256, 32, &length) == PSA_SUCCESS && length == 32;
  psa_hash_abort(&h);
  return ok;
}

bool File::open(Card& card, const char* name, bool append) {
  close();
  char p[40];
  card.path(p, name);
  file_.reset(card.fs_ ? new (std::nothrow) FIL() : nullptr);
  if (file_ && f_open(file_.get(), p, FA_WRITE | (append ? FA_OPEN_APPEND : FA_CREATE_ALWAYS)) == FR_OK) return true;
  file_.reset();
  return false;
}

bool File::write(const void* data, size_t size) {
  UINT written = 0;
  return file_ && f_write(file_.get(), data, size, &written) == FR_OK && written == size;
}

bool File::sync() { return file_ && f_sync(file_.get()) == FR_OK; }

bool File::close() {
  if (!file_) return true;
  const bool ok = f_close(file_.get()) == FR_OK;
  file_.reset();
  return ok;
}

#if CYD_DEBUG
void test(int kilobytes) {
  constexpr char kName[] = "WRITTEST.TMP";
  constexpr size_t kBlock = 4096;
  const uint32_t before = heap_caps_get_free_size(MALLOC_CAP_8BIT);
  Card card;
  std::unique_ptr<uint32_t[]> block(new (std::nothrow) uint32_t[kBlock / 4]);
  if (!block || !card.open()) {
    Serial.println("write: no card or no memory");
    return;
  }
  uint32_t start = millis();
  const uint64_t space = card.freeBytes();
  Serial.printf("write: %u MB free, counted in %ums\n", unsigned(space >> 20), unsigned(millis() - start));
  auto fill = [&](int k) {
    for (size_t i = 0; i < kBlock / 4; ++i) block[i] = (k * kBlock + i) * 2654435761u;
  };
  bool ok = true;
  uint32_t slowest = 0, lowest = UINT32_MAX;
  start = millis();
  {
    File f;
    ok = f.open(card, kName, false);
    for (int k = 0; ok && k < kilobytes / 4; ++k) {
      if (k == kilobytes / 8) ok = f.close() && f.open(card, kName, true);  // continue later
      fill(k);
      const uint32_t t = millis();
      ok = ok && f.write(block.get(), kBlock);
      slowest = max<uint32_t>(slowest, millis() - t);
      lowest = min<uint32_t>(lowest, heap_caps_get_free_size(MALLOC_CAP_8BIT));
    }
    ok = f.close() && ok;
  }
  const uint32_t took = millis() - start;
  Serial.printf("write: %s, %d KB in %ums, slowest block %ums, memory %u to %u\n", ok ? "ok" : "FAILED", kilobytes,
                unsigned(took), unsigned(slowest), unsigned(before), unsigned(lowest));
  // Read with our own reader.
  std::unique_ptr<uint32_t[]> found(new (std::nothrow) uint32_t[kBlock / 4]);
  start = millis();
  ok = found && card.size(kName) == int64_t(kilobytes / 4) * int(kBlock) && sd_card::readTest(kName, [&](card::Source& s) {
    for (int k = 0; k < kilobytes / 4; ++k) {
      fill(k);
      if (!s.read(k * kBlock, found.get(), kBlock) || memcmp(found.get(), block.get(), kBlock)) return false;
    }
    return true;
  });
  Serial.printf("read again: %s, %ums\n", ok ? "ok" : "FAILED", unsigned(millis() - start));
  ok = card.rename(kName, "WRITTES2.TMP") && card.size(kName) < 0 && card.remove("WRITTES2.TMP") && card.size("WRITTES2.TMP") < 0;
  Serial.printf("rename and delete: %s, free as before: %d\n", ok ? "ok" : "FAILED", card.freeBytes() == space);
  int files = 0;
  card.list([&](const char* name, uint32_t size) {
    ++files;
    Serial.printf("  %s %u\n", name, unsigned(size));
  });
  Serial.printf("%d files\n", files);
}
#endif

}  // namespace sd_writer
