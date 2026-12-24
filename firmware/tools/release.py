#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
"""Makes a version for the updates over the internet (see docs/UPDATES.md).

  release.py key                   creates the key pair, once for all time
  release.py make NUMBER [test]    collects program and card files in firmware/release and signs
                                   the list. "test": only for test devices
  release.py check FILE            checks the signature of a list with the public key

Needs the release build (pio run -d firmware -e release) and firmware/card_files. Only files that
changed since the versions already in firmware/release are copied; the list refers to the others.
"""
import base64
import datetime
import hashlib
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys

WORK = pathlib.Path(os.environ.get("RELEASE_WORK", pathlib.Path(__file__).resolve().parent.parent))
KEYS, OUT = WORK / "release_key", WORK / "release"
PRIVATE, PUBLIC = KEYS / "private.pem", WORK / "src/update/public_key.hpp"
CARD = ("airports.bin", "cities.bin", "layout.bin", "map.bin", "routes.bin")  # as in src/board/sd_card.cpp
BOOT_APP = pathlib.Path.home() / ".platformio/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin"
BOARD, FORMAT, MAX_PROGRAM, SHOWN_CHANGES, MAX_LIST = "JC2432W328C", 1, 0x1F0000, 20, 12000


def openssl(*args, data=None):
    return subprocess.run(["openssl", *args], input=data, capture_output=True, check=True).stdout


def point():
    """The public key as 65 bytes: the end of its DER form."""
    return openssl("pkey", "-in", str(PRIVATE), "-pubout", "-outform", "DER")[-65:]


def make_key():
    if PRIVATE.exists():
        sys.exit(f"{PRIVATE} exists. Devices with its public key accept no other one, so it is not replaced.")
    KEYS.mkdir(mode=0o700, exist_ok=True)
    os.umask(0o077)
    openssl("genpkey", "-algorithm", "EC", "-pkeyopt", "ec_paramgen_curve:P-256", "-out", str(PRIVATE))
    numbers = [f"0x{b:02X}" for b in point()]
    lines = ",\n     ".join(", ".join(numbers[i:i + 13]) for i in range(0, 65, 13))
    os.umask(0o022)
    PUBLIC.parent.mkdir(parents=True, exist_ok=True)
    PUBLIC.write_text("// SPDX-License-Identifier: GPL-3.0-or-later\n// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md\n"
                      "// Made by firmware/tools/release.py. Updates have to be signed with the private key for it.\n"
                      "// More than one key is possible, for example a spare one.\n#pragma once\n\n"
                      '#include "update/release.hpp"\n\nnamespace update {\n\n'
                      f"constexpr PublicKey kPublicKeys[] = {{\n    {{{lines}}},\n}};\n\n}}  // namespace update\n")
    print(f"private key: {PRIVATE}\nKeep a copy at a safe place: without it no device can be updated any more.")


def sign(text):
    """64 bytes r and s in base64, a line feed, the text."""
    der = openssl("dgst", "-sha256", "-sign", str(PRIVATE), data=text)
    assert der[0] == 0x30 and der[2] == 2
    r = der[4:4 + der[3]]
    s = der[4 + der[3] + 2:]
    raw = b"".join(int.from_bytes(x, "big").to_bytes(32, "big") for x in (r, s))
    return base64.b64encode(raw) + b"\n" + text


def check(path):
    signature, text = path.read_bytes().split(b"\n", 1)
    raw = base64.b64decode(signature, validate=True)

    def number(b):
        b = b.lstrip(b"\0") or b"\0"
        b = b"\0" + b if b[0] & 0x80 else b
        return bytes([2, len(b)]) + b
    body = number(raw[:32]) + number(raw[32:])
    der = bytes([0x30, len(body)]) + body
    temporary = path.with_suffix(".sig")
    temporary.write_bytes(der)
    public = path.with_suffix(".pub")
    # From the source code, so it also works without the private key. The first bytes say "P-256".
    numbers = re.search(r"kPublicKeys\[\] = \{(.*?)\};", PUBLIC.read_text(), re.S)[1]
    key = bytes(int(n, 16) for n in re.findall(r"0x([0-9A-F]{2})\b", numbers)[:65])
    public.write_bytes(openssl("pkey", "-pubin", "-inform", "DER", data=bytes.fromhex("3059301306072a8648ce3d020106082a8648ce3d030107034200") + key))
    try:
        openssl("dgst", "-sha256", "-verify", str(public), "-signature", str(temporary), data=text)
    except subprocess.CalledProcessError:
        sys.exit("WRONG signature")
    finally:
        temporary.unlink()
        public.unlink()
    return json.loads(text)


def changes():
    found = []
    for line in (WORK / "CHANGES.md").read_text().splitlines():
        if m := re.fullmatch(r"## (\d+) (\S+)", line):
            found.append({"version": int(m[1]), "name": m[2], "text": []})
        elif line.startswith("* ") and found:
            found[-1]["text"].append(line[2:])
    for a, b in zip(found, found[1:]):
        assert a["version"] == b["version"] + 1, "the numbers in CHANGES.md have to go down by one"
    for c in found:
        assert c["text"] and all(ch < "\x7f" for t in c["text"] for ch in t), "text missing, or not only ASCII"
    return found


def complete(target, name):
    """One file for a new board, from address 0 on: start program, places of the memory, program. For the
    installation page and esptool. Between them is nothing (0xFF), so it also clears the settings."""
    build = WORK / ".pio/build/release"
    parts = {0x1000: build / "bootloader.bin", 0x8000: build / "partitions.bin", 0xE000: BOOT_APP, 0x10000: build / "firmware.bin"}
    if not all(p.exists() for p in parts.values()):
        print("no complete file: bootloader.bin, partitions.bin or boot_app0.bin is missing")
        return
    image = bytearray()
    for address, part in parts.items():
        assert len(image) <= address, f"{part.name} does not fit"
        image += b"\xff" * (address - len(image)) + part.read_bytes()
    assert image[0x1000] == 0xE9 and image[0x10000] == 0xE9 and image[0x8000:0x8002] == b"\xaa\x50", "not a flash image"
    target.write_bytes(image)
    # For ESP Web Tools: install/manifest.json.
    (target.parent / "manifest.json").write_text(json.dumps({
        "name": "jRadar", "version": name, "new_install_prompt_erase": False,
        "builds": [{"chipFamily": "ESP32", "parts": [{"path": target.name, "offset": 0}]}]}, indent=2) + "\n")


def make(version, channel):
    all_changes = changes()
    assert all_changes[0]["version"] == version, f"CHANGES.md begins with {all_changes[0]['version']}, not {version}"
    name = all_changes[0]["name"]
    header = (WORK / "src/version.hpp").read_text()
    assert f'kVersion = "{name}"' in header and f"kRelease = {version};" in header, f"version.hpp is not {version}, {name}"
    folder = OUT / f"v{version}"
    if (folder / "release.json").exists() and (OUT / "stable.json").exists():
        assert check(OUT / "stable.json")["version"] < version, "this version is already out: take the next number"
    old = {}  # (name, hash) of the files that exist already
    for f in sorted(OUT.glob("v*/release.json")):
        if f.parent != folder:
            old.update({(i["name"], i["sha256"]): i["path"] for i in check(f)["files"]})
    shutil.rmtree(folder, ignore_errors=True)
    folder.mkdir(parents=True)

    def item(source, target, limit):
        data = source.read_bytes()
        assert 0 < len(data) <= limit, f"{source}: {len(data)} bytes"
        digest = hashlib.sha256(data).hexdigest()
        path = old.get((target, digest))
        if not path:
            path = f"v{version}/{target}"
            shutil.copyfile(source, folder / target)
        return {"name": target, "path": path, "size": len(data), "sha256": digest}

    firmware = WORK / ".pio/build/release/firmware.bin"
    assert name.encode() in firmware.read_bytes(), "the release build is older than version.hpp"
    content = {"format": FORMAT, "board": BOARD, "version": version, "name": name,
               "date": datetime.date.today().isoformat(), "program": item(firmware, "firmware.bin", MAX_PROGRAM),
               "files": [item(WORK / "card_files" / n, n, 64 << 20) for n in os.environ.get("RELEASE_FILES", " ".join(CARD)).split()],
               "changes": all_changes[:SHOWN_CHANGES]}
    signed = sign(json.dumps(content, separators=(",", ":")).encode())
    assert len(signed) <= MAX_LIST, "the list is too long for the device"
    for target in [folder / "release.json", OUT / "test.json"] + ([] if channel == "test" else [OUT / "stable.json"]):
        target.write_bytes(signed)
        check(target)
    complete(folder / "jradar-complete.bin", name)
    new = [i["name"] for i in [content["program"], *content["files"]] if i["path"].startswith(f"v{version}/")]
    print(f"version {version} ({name}), {channel}: {len(signed)} bytes of list, new: {', '.join(new)}")


if __name__ == "__main__":
    if sys.argv[1:] == ["key"]:
        make_key()
    elif len(sys.argv) in (3, 4) and sys.argv[1] == "make" and sys.argv[3:] in ([], ["test"]):
        make(int(sys.argv[2]), "test" if sys.argv[3:] else "stable")
    elif len(sys.argv) == 3 and sys.argv[1] == "check":
        print("signature ok, version", check(pathlib.Path(sys.argv[2]))["version"])
    else:
        sys.exit(__doc__)
