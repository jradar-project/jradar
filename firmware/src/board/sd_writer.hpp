// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// Writes files to the SD card, only for updates: about 1.5 KB of memory while it exists. Uses the file
// system of the libraries (FatFs). Reading the tables goes on meanwhile (sd_card.hpp), because
// the driver allows one sector access after the other. Files that are being read must not be changed.
#pragma once

#include <ff.h>

#include <cstdint>
#include <functional>
#include <memory>

namespace sd_writer {

class Card {
 public:
  Card() = default;
  ~Card();
  Card(const Card&) = delete;
  Card& operator=(const Card&) = delete;

  // false: no card, no memory, not readable, or another task writes at the moment. Two at the same
  // time are not possible: the second one would take the file system away from the first.
  bool open();
  uint64_t freeBytes();
  int64_t size(const char* name);  // -1: there is no such file
  bool remove(const char* name);   // also true if it is not there
  bool rename(const char* from, const char* to);  // replaces nothing
  // Calls use(n) for each part of the file in the buffer, until it returns false.
  bool read(const char* name, void* buffer, size_t bufferSize, const std::function<bool(size_t)>& use);
  // SHA-256 of the content as it is on the card.
  bool hash(const char* name, void* buffer, size_t bufferSize, uint8_t (&sha256)[32]);
  // Calls use(name, size) for each file in the main folder.
  template <class Use>
  bool list(Use use) {
    auto info = std::make_unique<FILINFO>();
    FF_DIR dir;
    if (f_opendir(&dir, root_) != FR_OK) return false;
    bool ok;
    while ((ok = f_readdir(&dir, info.get()) == FR_OK) && info->fname[0]) {
      if (!(info->fattrib & (AM_DIR | AM_HID | AM_SYS))) use(info->fname, uint32_t(info->fsize));
    }
    f_closedir(&dir);
    return ok;
  }

 private:
  friend class File;
  void path(char (&out)[40], const char* name) const;
  std::unique_ptr<FATFS> fs_;
  char root_[4] = "";
};

bool inUse();  // by any task: do not start the card again now

// Open files are closed by the destructor, but only close() tells whether all went well.
class File {
 public:
  ~File() { close(); }
  bool open(Card& card, const char* name, bool append);  // creates it if necessary
  bool write(const void* data, size_t size);
  bool sync();  // now it would survive a loss of power
  bool close();

 private:
  std::unique_ptr<FIL> file_;
};

#if CYD_DEBUG
void test(int kilobytes);  // writes, reads and deletes a file, prints the speed
#endif

}  // namespace sd_writer
