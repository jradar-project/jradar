#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
# Makes images of SD cards in the folder $1: FAT32 with and without a partition
# table, FAT16, and one with files in many pieces. Needs card_files.
set -e
cd "$(dirname "$0")/.."
cp card_files/airports.bin card_files/map.bin "$1"
cd "$1"
head -c 700 map.bin >small.bin
make() {  # folder, sectors, start of the partition, options for mkfs.fat
  mkdir -p "$1"
  truncate -s $(($2 * 512)) "$1/card.img"
  if [ "$3" != 0 ]; then  # partition table: type 0x0C from this sector on
    { head -c 446 /dev/zero; printf '\000\000\000\000\014\000\000\000\000\010\000\000\000\000\002\000'
      head -c 48 /dev/zero; printf '\125\252'; } | dd of="$1/card.img" conv=notrunc status=none
  fi
  mkfs.fat $4 --offset "$3" "$1/card.img" $((($2 - $3) / 2)) >/dev/null
  img="$1/card.img@@$(($3 * 512))"
  mmd -i "$img" ::folder
}
copy() { mcopy -o -i "$img" "$@" ::; }
make fat32 140000 0 "-F 32 -s 1"; copy airports.bin map.bin small.bin
make partition 640000 2048 "-F 32 -s 8"; copy airports.bin map.bin small.bin
make fat16 120000 0 "-F 16 -s 4"; copy airports.bin map.bin small.bin
# Pieces: fill the card, delete every second file, copy into the gaps.
make pieces 140000 0 "-F 32 -s 1"
mkdir -p fill
i=0; while [ $i -lt 172 ]; do head -c 400000 /dev/zero >fill/f$i.x; i=$((i + 1)); done
copy fill/*.x
mdel -i "$img" "::f*1.x" "::f*3.x" "::f*5.x" "::f*7.x" "::f*9.x"
copy small.bin airports.bin map.bin
