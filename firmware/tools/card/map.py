#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
"""Builds map.bin for the SD card from Natural Earth 1:10m (public domain):
borders, coasts, lakes and rivers as lines, in tiles and three levels of detail.
Format: docs/CARD_FORMAT.md. Coasts and lake shores always have the water on the
LEFT side of the line.
"""
import collections
import math
import struct
import zipfile

import tables

# Level: size of a tile in degrees, largest error in degrees, for ranges up to NM.
LEVELS = [(1, 0.0015, 25), (2, 0.006, 50), (4, 0.015, 100)]
COAST, LAKE, RIVER, BORDER = range(4)


def shapes(name):
    """(attributes, rings) of a shapefile without extra packages."""
    with zipfile.ZipFile(tables.RAW / f"ne_10m_{name}.zip") as z:
        base = next(n for n in z.namelist() if n.endswith(".shp"))[:-4]
        shp, dbf = z.read(base + ".shp"), z.read(base + ".dbf")
    count, head, size = struct.unpack("<IHH", dbf[4:12])
    fields, at = [], 1
    for i in range((head - 33) // 32):
        d = dbf[32 + 32 * i:64 + 32 * i]
        fields.append((d[:11].split(b"\0")[0].decode().lower(), at, d[16]))
        at += d[16]
    pos, i = 100, 0
    while pos < len(shp):
        length = struct.unpack(">I", shp[pos + 4:pos + 8])[0] * 2
        row = dbf[head + i * size:head + (i + 1) * size]
        attributes = {n: row[a:a + w].decode("utf-8", "replace").strip("\0 ") for n, a, w in fields}
        b = shp[pos + 8:pos + 8 + length]
        if struct.unpack("<I", b[:4])[0] in (3, 5, 13, 15):
            parts, points = struct.unpack("<II", b[36:44])
            starts = list(struct.unpack(f"<{parts}I", b[44:44 + 4 * parts])) + [points]
            xy = struct.unpack(f"<{2 * points}d", b[44 + 4 * parts:44 + 4 * parts + 16 * points])
            yield attributes, [[(xy[2 * k], xy[2 * k + 1]) for k in range(s, e)] for s, e in zip(starts, starts[1:])]
        pos += 8 + length
        i += 1


def simplify(line, error):
    """Douglas-Peucker with longitudes scaled by the latitude."""
    if len(line) < 3:
        return line
    closed = line[0] == line[-1]
    if closed:  # split a ring at the point farthest from its start
        far = max(range(len(line)), key=lambda i: math.dist(line[i], line[0]))
        if far in (0, len(line) - 1):
            return line
        return simplify(line[:far + 1], error)[:-1] + simplify(line[far:], error)
    keep, stack = {0, len(line) - 1}, [(0, len(line) - 1)]
    while stack:
        a, b = stack.pop()
        (x0, y0), (x1, y1) = line[a], line[b]
        c = max(0.1, math.cos(math.radians((y0 + y1) / 2)))
        dx, dy = (x1 - x0) * c, y1 - y0
        length = math.hypot(dx, dy)
        worst, at = error, None
        for i in range(a + 1, b):
            px, py = (line[i][0] - x0) * c, line[i][1] - y0
            d = abs(px * dy - py * dx) / length if length else math.hypot(px, py)
            if length:  # beyond the ends the distance to the end counts
                t = (px * dx + py * dy) / length ** 2
                if t < 0:
                    d = math.hypot(px, py)
                elif t > 1:
                    d = math.hypot(px - dx, py - dy)
            if d > worst:
                worst, at = d, i
        if at is not None:
            keep.add(at)
            stack += [(a, at), (at, b)]
    return [line[i] for i in sorted(keep)]


def area(ring):
    return sum(x0 * y1 - x1 * y0 for (x0, y0), (x1, y1) in zip(ring, ring[1:])) / 2


def lines():
    """(kind, importance, points). Importance: small numbers are important."""
    for _, rings in shapes("land"):
        for ring in rings:
            # Land is on the right already. Cuts along the edge of the world are no coast.
            part = [ring[0]]
            for p, q in zip(ring, ring[1:]):
                if (abs(p[0]) > 179.99 and abs(q[0]) > 179.99) or (p[1] < -89.9 and q[1] < -89.9):
                    if len(part) > 1:
                        yield COAST, 0, part
                    part = [q]
                else:
                    part.append(q)
            if len(part) > 1:
                yield COAST, 0, part
    for name in ("lakes", "lakes_europe"):
        for a, rings in shapes(name):
            for ring in rings:
                yield LAKE, int(float(a["scalerank"] or 9)), ring[::-1]  # water was on the right
    for name in ("rivers_lake_centerlines", "rivers_europe"):
        for a, parts in shapes(name):
            if "Lake Centerline" in a["featurecla"]:
                continue
            for part in parts:
                yield RIVER, int(float(a["scalerank"] or 9)), part
    for a, parts in shapes("admin_0_boundary_lines_land"):
        for part in parts:
            yield BORDER, 0, part


def cut(line, size):
    """Cuts a line at the edges of the tiles: (column, row, points)."""
    tile, part = None, []
    for p, q in zip(line, line[1:]):
        # Points where the segment crosses a tile edge.
        ts = {0.0, 1.0}
        for k in (0, 1):
            a, b = p[k], q[k]
            if a != b:
                low, high = sorted((a, b))
                for g in range(math.ceil(low / size), math.floor(high / size) + 1):
                    ts.add((g * size - a) / (b - a))
        ts = sorted(t for t in ts if 0 <= t <= 1)
        points = [(p[0] + (q[0] - p[0]) * t, p[1] + (q[1] - p[1]) * t) for t in ts]
        for a, b in zip(points, points[1:]):
            if a == b:
                continue
            mx, my = (a[0] + b[0]) / 2, (a[1] + b[1]) / 2
            here = (min(int(360 / size) - 1, max(0, int((mx + 180) // size))), min(int(180 / size) - 1, max(0, int((my + 90) // size))))
            if here != tile:
                if len(part) > 1:
                    yield *tile, part
                tile, part = here, [a]
            part.append(b)
    if len(part) > 1:
        yield *tile, part


def build():
    everything = [(kind, importance, line) for kind, importance, line in lines() if len(line) > 1]
    sections, info = [], []
    for size, error, _ in LEVELS:
        tiles = collections.defaultdict(list)
        segments = 0
        for kind, importance, line in everything:
            if kind == LAKE and math.sqrt(abs(area(line))) < 4 * error:
                continue  # only a dot at this scale
            if kind == RIVER and importance > {1: 12, 2: 9, 4: 7}[size]:
                continue
            for column, row, part in cut(simplify(line, error), size):
                tiles[column, row].append((kind, importance, part))
                segments += len(part) - 1
        columns, rows = 360 // size, 180 // size
        data, index = bytearray(), []
        for row in range(rows):
            for column in range(columns):
                index.append(len(data))
                west, south = column * size - 180, row * size - 90
                for kind, importance, part in sorted(tiles.get((column, row), []), key=lambda t: t[0]):
                    # Positions as 0 to 65535 within the tile. At most 255 points each.
                    points = [tuple(min(65535, max(0, round(v / size * 65535))) for v in (x - west, y - south)) for x, y in part]
                    points = [p for i, p in enumerate(points) if i == 0 or p != points[i - 1]]
                    for s in range(0, len(points) - 1, 254):
                        piece = points[s:s + 255]
                        if len(piece) > 1:
                            data += struct.pack("<BBH", kind | min(importance, 15) << 4, len(piece), 0)
                            data += b"".join(struct.pack("<HH", *p) for p in piece)
        index.append(len(data))
        sections += [(struct.pack(f"<{len(index)}I", *index), len(index)), (bytes(data), len(data))]
        info.append(f"  {size} degree tiles: {segments} segments, largest tile {max(b - a for a, b in zip(index, index[1:]))} bytes")
    tables.write("map.bin", b"CYDM", [], sections)
    print("\n".join(info))


if __name__ == "__main__":
    build()
