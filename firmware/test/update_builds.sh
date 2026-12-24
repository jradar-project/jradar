#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
# Builds two debug versions to test installing, in the folder $1: 2 works, 3 crashes 8 s after the start.
set -e
cd "$(dirname "$0")/.."
build() {  # number, more flags
  PLATFORMIO_BUILD_DIR="$out/build$1" PLATFORMIO_BUILD_FLAGS="-D CYD_TEST_RELEASE=$1 $2" pio run -e debug >"$out/$1.log" 2>&1
  cp "$out/build$1/debug/firmware.bin" "$out/firmware$1.bin"
}
out=$1
mkdir -p "$out"
build 2 "" &
a=$!
build 3 "-D CYD_TEST_FAULT=1" &
wait $a
wait $!
