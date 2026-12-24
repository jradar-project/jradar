#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
# Compiles and runs the PC tests.
set -e
cd "$(dirname "$0")/../.."
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
run() {  # name of the test, arguments
  test=$1; shift
  g++ -std=c++17 -Wall -Wextra -g -O1 -fsanitize=address,undefined \
    -I firmware/src -I firmware/.pio/libdeps/debug/ArduinoJson/src "firmware/test/$test.cpp" -o "$dir/$test"
  "$dir/$test" "$@"
}
fat() {
  [ -f firmware/card_files/map.bin ] || { echo "fat tests skipped: no card files"; return; }
  mkdir "$dir/fat"
  firmware/test/fat_images.sh "$dir/fat"
  run test_fat "$dir/fat/fat32" "$dir/fat/partition" "$dir/fat/fat16" "$dir/fat/pieces"
}
release() {
  mkdir "$dir/release_files"
  sh firmware/test/release_files.sh "$dir/release_files"
  g++ -std=c++17 -Wall -Wextra -g -O1 -fsanitize=address,undefined -I firmware/src -I "$dir/release_files/src/update" \
    -I firmware/.pio/libdeps/debug/ArduinoJson/src firmware/test/test_release.cpp -o "$dir/test_release" -lmbedcrypto
  "$dir/test_release" "$dir/release_files"
}
# All at the same time; the output is shown one after the other.
run test_radar >"$dir/1" 2>&1 & a=$!
run test_card >"$dir/2" 2>&1 & b=$!
fat >"$dir/3" 2>&1 & c=$!
node firmware/test/test_web.js >"$dir/4" 2>&1 & d=$!
release >"$dir/5" 2>&1 & e=$!
failed=0
for p in $a $b $c $d $e; do wait "$p" || failed=1; done
cat "$dir/1" "$dir/2" "$dir/3" "$dir/4" "$dir/5"
exit $failed
