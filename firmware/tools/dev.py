#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
"""Send debug commands to the board and print the replies.

Run with python:
  dev.py [--reset] [--listen SECONDS] [COMMAND ...]
Commands: "tap X Y", "press X Y [MS]", "drag X0 Y0 X1 Y1 [MS]",
  "stat", "fakewifi" (test entries),
  "look ICAO RANGE" (testmode only, range in 0.1 NM: "look LFPG 10"),
  "weakpower" (shows the yellow button), "stat" and "testmode" clear it,
  "dropwifi", "badwifi", "outage" (test failures), "led P4 P16 P17" (0/1),
  "testmode" (default center, needed for shot, nothing stored until restart), "wait SECONDS", "shot FILE.ppm" (exact display content)
"""
import argparse
import sys
import time

import serial


def lines(s, seconds):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        raw = s.readline()
        if raw:
            yield raw.decode("utf-8", "replace").replace("\0", "").rstrip()


def show(s, seconds):
    for line in lines(s, seconds):
        print(line, flush=True)


def shot(s, path):
    s.write(b"shot\n")
    size, rows = None, []
    for line in lines(s, 60):
        if line.startswith("shot "):
            size = tuple(map(int, line.split()[1:]))
        elif size and line.startswith("r "):
            row = bytearray()
            for run in line.split()[1:]:
                n, c = (int(v, 16) for v in run.split(":"))
                r, g, b = c >> 11, c >> 5 & 63, c & 31
                row += bytes((r * 255 // 31, g * 255 // 63, b * 255 // 31)) * n
            if len(row) != size[0] * 3:
                sys.exit("shot: damaged row")
            rows.append(row)
        elif line == "ok: shot":
            break
        elif line == "error: shot":
            sys.exit("shot refused, send testmode first")
    if not size or len(rows) != size[1]:
        sys.exit("shot: incomplete")
    with open(path, "wb") as f:
        f.write(b"P6 %d %d 255\n" % size + b"".join(rows))
    print(f"shot: {path}")


def main():
    p = argparse.ArgumentParser(usage=__doc__)
    p.add_argument("--port", default="/dev/ttyUSB0")
    p.add_argument("--reset", action="store_true")
    p.add_argument("--listen", type=float, default=0)
    p.add_argument("commands", nargs="*")
    a = p.parse_args()
    with serial.Serial(a.port, 115200, timeout=0.1) as s:
        if a.reset:
            s.dtr = False
            s.rts = True
            time.sleep(0.1)
            s.reset_input_buffer()
            s.rts = False
            for line in lines(s, 5):
                print(line)
                if line.startswith("ready:"):
                    break
        for c in a.commands:
            word, _, rest = c.partition(" ")
            if word == "wait":
                show(s, float(rest))
            elif word == "shot":
                shot(s, rest)
            else:
                s.write(c.encode() + b"\n")
                ms = {"tap": 80, "press": 900, "drag": 400}.get(word, 0)
                n = {"press": 3, "drag": 5}.get(word)
                parts = rest.split()
                if n and len(parts) == n:
                    ms = int(parts[-1])
                show(s, ms / 1000 + 0.45)
        show(s, a.listen)


if __name__ == "__main__":
    main()
