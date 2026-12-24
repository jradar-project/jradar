#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
# Makes two versions with a key of its own in the folder $1, and lists that are signed but wrong.
set -e
root=$(cd "$(dirname "$0")/.." && pwd)
cd "$1"
export RELEASE_WORK="$PWD" RELEASE_FILES="a.bin b.bin"
mkdir -p src card_files .pio/build/release
printf aaaaa >card_files/a.bin
printf bbbbb >card_files/b.bin
version() {
  echo "constexpr const char* kVersion = \"$2\"; constexpr int kRelease = $1;" >src/version.hpp
  echo "program $2" >.pio/build/release/firmware.bin
}
python3 "$root/tools/release.py" key >/dev/null
version 1 1.0.0
printf '# Changes\n\n## 1 1.0.0\n* First version.\n' >CHANGES.md
python3 "$root/tools/release.py" make 1 >/dev/null
version 2 1.1.0
printf bbbbbb >card_files/b.bin
printf '# Changes\n\n## 2 1.1.0\n* New.\n* Better.\n\n## 1 1.0.0\n* First version.\n' >CHANGES.md
python3 "$root/tools/release.py" make 2 test >/dev/null
python3 - "$root/tools" <<'P'
import json, pathlib, sys
sys.path.insert(0, sys.argv[1])
import release
good = json.loads(pathlib.Path("release/v2/release.json").read_bytes().split(b"\n", 1)[1])
def bad(name, change):
    c = json.loads(json.dumps(good)); change(c)
    pathlib.Path(f"bad_{name}.json").write_bytes(release.sign(json.dumps(c).encode()))
bad("newer", lambda c: c.update(format=2))
bad("board", lambda c: c.update(board="other"))
bad("path", lambda c: c["files"][0].update(path="../x.bin"))
bad("slash", lambda c: c["files"][0].update(name="v1/x.bin"))
bad("big", lambda c: c["program"].update(size=0x1F0001))
bad("hash", lambda c: c["files"][0].update(sha256="0" * 63 + "x"))
bad("twice", lambda c: c["files"].append(c["files"][0]))
bad("zero", lambda c: c.update(version=0))
pathlib.Path("bad_json.json").write_bytes(release.sign(b'{"format":1,' + b" " * 50))
P
