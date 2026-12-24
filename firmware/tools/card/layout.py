#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
"""Builds layout.bin for the SD card: taxiways, terminals, buildings, aprons and
gates of the airports, from the files made by layout_extract.py (OpenStreetMap,
Open Database License 1.0). Format: docs/CARD_FORMAT.md.

Runways are not included: airports.bin has them with ends and width.
"layout.py demo": only Germany and Great Britain, for the environment "demo".
"""
import collections
import csv
import json
import math
import re
import struct
import sys

import tables
from map import area, simplify

RAW = tables.RAW / "layout"
TAXIWAY, TERMINAL, BUILDING, APRON, GATE = range(5)
KINDS = {"taxiway": TAXIWAY, "taxilane": TAXIWAY, "terminal": TERMINAL, "building": BUILDING, "hangar": BUILDING,
         "apron": APRON, "gate": GATE}
UNIT = 0.25  # meters
ERROR = 3.0  # meters, largest error after simplifying


def airports():
    """The same airports as in airports.bin."""
    result = []
    with open(tables.RAW / "airports.csv", encoding="utf-8") as f:
        for r in csv.DictReader(f):
            icao = r["icao_code"] if re.fullmatch("[A-Z]{4}", r["icao_code"]) else ""
            if icao and r["type"] in ("large_airport", "medium_airport", "small_airport"):
                result.append((icao, float(r["latitude_deg"]), float(r["longitude_deg"])))
    return result


def meters(lat, lon, lat0, lon0):
    return (lon - lon0) * 111320 * math.cos(math.radians(lat0)), (lat - lat0) * 110574


def inside(x, y, ring):
    c = False
    for (a, b), (e, f) in zip(ring, ring[1:] + ring[:1]):
        if (b > y) != (f > y) and x < (e - a) * (y - b) / (f - b) + a:
            c = not c
    return c


def main():
    places = airports()
    by_code = {a[0]: a for a in places}
    near = collections.defaultdict(list)
    for a in places:
        near[int(a[1] * 10), int(a[2] * 10)].append(a)

    def nearest(lat, lon, limit):
        best = None
        for dy in (-1, 0, 1):
            for dx in (-1, 0, 1):
                for a in near[int(lat * 10) + dy, int(lon * 10) + dx]:
                    d = math.hypot(*meters(lat, lon, a[1], a[2]))
                    if d < limit and (best is None or d < best[0]):
                        best = (d, a)
        return best and best[1]

    features = collections.defaultdict(dict)  # airport -> osm id -> feature
    paths = sorted(RAW.glob("*.json"))
    if sys.argv[1:] == ["demo"]:
        paths = [RAW / "europe_germany.json", RAW / "europe_great-britain.json"]
        tables.OUT = tables.OUT / "demo"
    for path in paths:
        data = json.loads(path.read_text())
        from layout_extract import rings
        outlines = collections.defaultdict(list)
        for f in data:
            if f["kind"] != "aerodrome" or f["geom"] == "point":
                continue
            for ring in rings(f["parts"]):
                xs, ys = [p[0] for p in ring], [p[1] for p in ring]
                if len(ring) < 4 or max(xs) - min(xs) > 0.3:
                    continue
                a = by_code.get(f["codes"][0]) if f["codes"] and f["codes"][0] else None
                a = a or nearest((min(ys) + max(ys)) / 2, (min(xs) + max(xs)) / 2, 2500)
                if a:
                    box = (min(xs), min(ys), max(xs), max(ys))
                    for cy in range(int(box[1] * 10), int(box[3] * 10) + 1):
                        for cx in range(int(box[0] * 10) - 1, int(box[2] * 10) + 1):
                            outlines[cy, cx].append((box, ring, a))
        for f in data:
            if f["kind"] not in KINDS or not f["parts"]:
                continue
            points = [p for part in f["parts"] for p in part]
            x, y = sum(p[0] for p in points) / len(points), sum(p[1] for p in points) / len(points)
            airport = next((a for b, ring, a in outlines[int(y * 10), math.floor(x * 10) if x >= 0 else int(x * 10) - 1] + outlines[int(y * 10), int(x * 10)]
                            if b[0] <= x <= b[2] and b[1] <= y <= b[3] and inside(x, y, ring)), None) or nearest(y, x, 2500)
            if airport:
                old = features[airport].get(f["osm"])
                # Terminals and hangars are found again as buildings.
                if not old or KINDS[old["kind"]] == BUILDING:
                    features[airport][f["osm"]] = f

    entries = []
    total = collections.Counter()
    for (icao, lat, lon), found in features.items():
        body, reach = bytearray(), [0, 0]
        count = collections.Counter()
        for f in sorted(found.values(), key=lambda f: KINDS[f["kind"]]):
            kind = KINDS[f["kind"]]
            name = tables.plain(f["name"] or "")
            name = name if re.fullmatch("[A-Za-z0-9 -]{1,4}", name) else ""
            parts = f["parts"]
            if f["geom"] == "rel":
                from layout_extract import rings
                parts = rings(parts)
            for part in parts:
                line = [meters(p[1], p[0], lat, lon) for p in part]
                if kind == GATE:
                    line = line[:1]
                else:
                    if len(line) < 2 or (kind in (BUILDING, TERMINAL) and abs(area(line + line[:1])) < 400):
                        continue
                    if kind != TAXIWAY and line[0] != line[-1]:
                        line.append(line[0])
                    line = simplify_flat(line)
                points = [(round(x / UNIT), round(y / UNIT)) for x, y in line]
                if any(abs(v) > 32767 for p in points for v in p):
                    continue
                reach = [max(reach[0], *(abs(p[0]) for p in points)), max(reach[1], *(abs(p[1]) for p in points))]
                for s in range(0, max(1, len(points) - 1), 254):
                    piece = points[s:s + 255]
                    body += struct.pack("<BB4s2x", kind, len(piece), name.encode())
                    body += b"".join(struct.pack("<hh", *p) for p in piece)
                    count[kind] += 1
                    count["points"] += len(piece)
        if count[TAXIWAY] or count[TERMINAL] or count[APRON]:
            entries.append((int(lat + 90), icao, lat, lon, reach, bytes(body), count))
            total.update(count)
    entries.sort(key=lambda e: (e[0], e[3]))
    rows, records, data = [0] * 181, bytearray(), bytearray()
    for row, icao, lat, lon, reach, body, _ in entries:
        rows[row + 1] += 1
        records += struct.pack("<4siiHHII", icao.encode(), round(lat * 1e5), round(lon * 1e5), *(min(65535, math.ceil(r * UNIT)) for r in reach),
                               len(data), len(body))
        data += body
    for i in range(1, 181):
        rows[i] += rows[i - 1]
    tables.write("layout.bin", b"CYDG", [], [(struct.pack("<181I", *rows), 181), (bytes(records), len(entries)), (bytes(data), len(data))])
    print("  taxiways {}, terminals {}, buildings {}, aprons {}, gates {}, points {}".format(*(total[k] for k in (0, 1, 2, 3, 4, "points"))))
    for e in sorted(entries, key=lambda e: -len(e[5]))[:8]:
        print(f"  {e[1]} {len(e[5]) / 1024:.1f} KB, {sum(v for k, v in e[6].items() if k != 'points')} lines")


def simplify_flat(line):
    """simplify() works in degrees with a scale by latitude: at latitude 0 there is none."""
    return [(x * 1e6, y * 1e6) for x, y in simplify([(x / 1e6, y / 1e6) for x, y in line], ERROR / 1e6)]


if __name__ == "__main__":
    main()
