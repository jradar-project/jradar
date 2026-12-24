#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
"""Takes the airport layouts out of OpenStreetMap extracts by Geofabrik (ODbL):
runways, taxiways, aprons, terminals, gates and large buildings on airports.

layout_extract.py REGION ...   for example: europe/germany europe/great-britain

For each region: download, check the MD5 sum, extract to
firmware/card_raw/layout/REGION.json, delete the large file. Finished regions are
skipped, so it can be started again. Needs only Python with numpy (pbf.py).
"""
import hashlib
import json
import math
import os
import pathlib
import subprocess
import sys
import time

import numpy as np

import pbf

RAW = pathlib.Path(__file__).resolve().parents[2] / "card_raw" / "layout"
KINDS = {"aerodrome", "runway", "taxiway", "taxilane", "apron", "terminal", "gate", "parking_position", "hangar"}
MIN_BUILDING = 1500  # square meters
CELL = 0.01  # degrees, grid for the areas of the airports


def nodes_near(block):
    st, groups, gr, la, lo = pbf.content(pbf.raw(*block))
    out = []
    for g in groups:
        for k, v in pbf.fields(g):
            if k != 2:
                continue
            d = dict(pbf.fields(v))
            y = (pbf.differences(d[8]) * gr + la) / 1e9
            x = (pbf.differences(d[9]) * gr + lo) / 1e9
            cell = np.floor((y + 90) / CELL).astype(np.int64) * 36000 + np.floor((x + 180) / CELL).astype(np.int64)
            m = np.isin(cell, CELLS)
            if m.any():
                ids = pbf.differences(d[1])[m]
                out += zip(ids.tolist(), x[m].tolist(), y[m].tolist())
    return out


def buildings_near(block):
    st, groups, *_ = pbf.content(pbf.raw(*block))
    out = []
    if b"building" not in st:
        return out
    key = st.index(b"building")
    for g in groups:
        for k, v in pbf.fields(g):
            if k != 3:
                continue
            d = dict(pbf.fields(v))
            if 2 not in d or 8 not in d or key not in pbf.packed(d[2]):
                continue
            n = pbf.differences(d[8]).tolist()
            if len(n) >= 4 and all(i in NODES for i in n):
                out.append((d[1], [NODES[i] for i in n]))
    return out


def area(points):
    k = math.cos(math.radians(points[0][1])) * 111320
    a = [((x - points[0][0]) * k, (y - points[0][1]) * 110574) for x, y in points]
    return abs(sum(x0 * y1 - x1 * y0 for (x0, y0), (x1, y1) in zip(a, a[1:] + a[:1]))) / 2


def rings(parts):
    """Joins the parts of an outline."""
    parts, result = [list(map(tuple, p)) for p in parts if len(p) > 1], []
    while parts:
        ring = parts.pop(0)
        joined = True
        while joined and ring[0] != ring[-1]:
            joined = False
            for i, p in enumerate(parts):
                if p[0] == ring[-1] or p[-1] == ring[-1]:
                    ring += (p if p[0] == ring[-1] else p[::-1])[1:]
                    parts.pop(i)
                    joined = True
                    break
        result.append(ring)
    return result


def inside(x, y, ring):
    c = False
    for (a, b), (e, f) in zip(ring, ring[1:] + ring[:1]):
        if (b > y) != (f > y) and x < (e - a) * (y - b) / (f - b) + a:
            c = not c
    return c


def extract(path, target):
    global CELLS, NODES
    start = time.time()
    pbf.path = str(path)
    temporary = target.with_suffix(".aeroway")
    here = pathlib.Path(__file__).parent
    subprocess.run([sys.executable, here / "pbf.py", path, temporary], check=True)
    features = [f for f in json.loads(temporary.read_text()) if f["kind"] in KINDS]
    temporary.unlink()

    outlines = [r for f in features if f["kind"] == "aerodrome" and f["geom"] != "point" for r in rings(f["parts"]) if len(r) > 3]
    cells = set()
    boxes = []
    for r in outlines:
        xs, ys = [p[0] for p in r], [p[1] for p in r]
        box = (min(xs), min(ys), max(xs), max(ys))
        if box[2] - box[0] > 0.3 or box[3] - box[1] > 0.3:
            continue  # wrong data
        boxes.append((box, r))
        for cy in range(math.floor((box[1] + 90) / CELL), math.floor((box[3] + 90) / CELL) + 1):
            for cx in range(math.floor((box[0] + 180) / CELL), math.floor((box[2] + 180) / CELL) + 1):
                cells.add(cy * 36000 + cx)
    CELLS = np.array(sorted(cells))
    work = pbf.blocks(path)
    NODES = {i: (x, y) for part in pbf.run(nodes_near, work) for i, x, y in part}
    found = 0
    for part in pbf.run(buildings_near, work):
        for number, points in part:
            if area(points) < MIN_BUILDING:
                continue
            x, y = sum(p[0] for p in points) / len(points), sum(p[1] for p in points) / len(points)
            if any(b[0] <= x <= b[2] and b[1] <= y <= b[3] and inside(x, y, r) for b, r in boxes):
                features.append({"kind": "building", "geom": "closed", "osm": f"w{number}", "tags": {}, "parts": [points], "name": None})
                found += 1
    slim = [{"kind": f["kind"], "geom": f["geom"], "name": f["name"], "osm": f["osm"], "width": f["tags"].get("width"),
             "codes": [f["tags"].get("icao"), f["tags"].get("iata")] if f["kind"] == "aerodrome" else None, "parts": f["parts"]} for f in features]
    target.write_text(json.dumps(slim))
    print(f"{target.name}: {len(slim)} features, {len(boxes)} airports with outline, {found} buildings, {time.time() - start:.0f} s", flush=True)


def main():
    RAW.mkdir(parents=True, exist_ok=True)
    for region in sys.argv[1:]:
        target = RAW / (region.replace("/", "_") + ".json")
        if target.exists():
            print(region, "is ready", flush=True)
            continue
        url = f"https://download.geofabrik.de/{region}-latest.osm.pbf"
        path = RAW / (region.replace("/", "_") + ".osm.pbf")
        start = time.time()
        subprocess.run(["curl", "-sSfL", "--retry", "5", "-C", "-", "-A", "cyd-radar-card-tool", "-o", path, url], check=True)
        wanted = subprocess.run(["curl", "-sSfL", "-A", "cyd-radar-card-tool", url + ".md5"], check=True, capture_output=True, text=True).stdout.split()[0]
        with open(path, "rb") as f:
            got = hashlib.file_digest(f, "md5").hexdigest()
        size = path.stat().st_size / 1e6
        print(f"{region}: {size:.0f} MB in {time.time() - start:.0f} s, checksum {'ok' if got == wanted else 'WRONG'}", flush=True)
        if got != wanted:
            path.unlink()
            sys.exit(1)
        extract(path, target)
        path.unlink()


if __name__ == "__main__":
    os.nice(10)
    main()
