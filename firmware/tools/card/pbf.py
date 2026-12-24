#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
"""Reads OpenStreetMap extracts (.osm.pbf) with nothing but Python and numpy. Used by layout_extract.py.

pbf.py IN.osm.pbf OUT.json   writes everything with the tag "aeroway"

The format is described at https://wiki.openstreetmap.org/wiki/PBF_Format. The numbers of the
fields below are from there.
"""
import json
import multiprocessing
import struct
import sys
import time
import zlib

import numpy as np

WORKERS = 8
NODES, DENSE, WAYS, RELATIONS = 1, 2, 3, 4  # fields of a group
WAY = 1  # type of a member of a relation

path = ""     # the file, for raw()
needed = ()   # numbers of ways or nodes, for the workers


# ---- Protocol buffers ----------------------------------------------------

def varint(data, at):
    result = shift = 0
    while True:
        byte = data[at]
        at += 1
        result |= (byte & 127) << shift
        shift += 7
        if byte < 128:
            return result, at


def fields(data):
    """(number, value) of each field of a message."""
    at, end = 0, len(data)
    while at < end:
        tag, at = varint(data, at)
        kind = tag & 7
        if kind == 0:
            value, at = varint(data, at)
        else:
            if kind == 2:
                size, at = varint(data, at)
            else:
                size = 4 if kind == 5 else 8
            value = data[at:at + size]
            at += size
        yield tag >> 3, value


def packed(data):
    """A list of varints as an array."""
    a = np.frombuffer(data, np.uint8)
    if not len(a):
        return np.zeros(0, np.int64)
    ends = np.flatnonzero(a < 128)
    starts = np.concatenate(([0], ends[:-1] + 1))
    sizes = ends - starts + 1
    result = np.zeros(len(ends), np.uint64)
    for i in range(int(sizes.max())):
        longer = sizes > i
        result[longer] |= (a[starts[longer] + i] & 127).astype(np.uint64) << np.uint64(7 * i)
    return result.astype(np.int64)


def differences(data):
    """Signed numbers, each stored as the difference to the one before."""
    n = packed(data)
    return np.cumsum((n >> 1) ^ -(n & 1))


# ---- OpenStreetMap -------------------------------------------------------

def blocks(file_name):
    """(position, size) of all blocks with data."""
    result = []
    with open(file_name, "rb") as f:
        while head := f.read(4):
            header = dict(fields(f.read(struct.unpack(">I", head)[0])))
            if header[1] == b"OSMData":
                result.append((f.tell(), header[3]))
            f.seek(header[3], 1)
    return result


def raw(position, size):
    """The unpacked content of a block."""
    with open(path, "rb") as f:
        f.seek(position)
        blob = f.read(size)
    for number, value in fields(blob):
        if number == 1:
            return value
        if number == 3:
            return zlib.decompress(value)
    raise ValueError("unknown compression")


def content(block):
    """Texts, groups, and step and origin of the coordinates."""
    texts, groups = [], []
    step, lat, lon = 100, 0, 0
    for number, value in fields(block):
        if number == 1:
            texts = [text for _, text in fields(value)]
        elif number == 2:
            groups.append(value)
        elif number == 17:
            step = value
        elif number == 19:
            lat = value
        elif number == 20:
            lon = value
    return texts, groups, step, lat, lon


def tags(texts, keys, values):
    return {texts[k].decode(): texts[v].decode() for k, v in zip(packed(keys), packed(values))}


def dense_tags(texts, numbers):
    """Tags of the nodes of a group: key, value, key, value, 0 for each node."""
    at = 0
    while at < len(numbers):
        found = {}
        while numbers[at]:
            found[texts[numbers[at]].decode()] = texts[numbers[at + 1]].decode()
            at += 2
        at += 1
        yield found


def run(function, work):
    with multiprocessing.get_context("fork").Pool(WORKERS) as pool:
        yield from pool.imap(function, work, chunksize=8)


# ---- Everything with the tag "aeroway" -----------------------------------

def aeroways(position):
    """Ways, relations and nodes with this tag."""
    ways, relations, nodes = [], [], []
    block = raw(*position)
    if b"\x07aeroway" not in block:
        return ways, relations, nodes
    texts, groups, step, lat, lon = content(block)
    if b"aeroway" not in texts:
        return ways, relations, nodes
    key = texts.index(b"aeroway")
    for group in groups:
        for number, value in fields(group):
            if number not in (DENSE, WAYS, RELATIONS):
                continue
            d = dict(fields(value))
            if number == DENSE:
                keys_values = packed(d.get(10, b""))
                if key not in keys_values:
                    continue
                ids, ys, xs = (differences(d[i]) for i in (1, 8, 9))
                for i, found in enumerate(dense_tags(texts, keys_values.tolist())):
                    if "aeroway" in found:
                        nodes.append((int(ids[i]), found, [(int(xs[i]) * step + lon) / 1e9, (int(ys[i]) * step + lat) / 1e9]))
            elif 2 in d and key in packed(d[2]):
                found = tags(texts, d[2], d[3])
                if number == WAYS:
                    ways.append((d[1], found, differences(d.get(8, b"")).tolist()))
                else:
                    roles = [texts[i].decode() for i in packed(d[8])]
                    relations.append((d[1], found, list(zip(differences(d[9]).tolist(), packed(d[10]).tolist(), roles))))
    return ways, relations, nodes


def needed_ways(position):
    """The nodes of ways that belong to a relation, but have no tag themselves."""
    result = []
    for group in content(raw(*position))[1]:
        for number, value in fields(group):
            if number == WAYS and varint(value, 1)[0] in needed:
                result.append((varint(value, 1)[0], differences(dict(fields(value)).get(8, b"")).tolist()))
    return result


def needed_nodes(position):
    result = []
    _, groups, step, lat, lon = content(raw(*position))
    for group in groups:
        for number, value in fields(group):
            if number != DENSE:
                continue
            d = dict(fields(value))
            ids = differences(d[1])
            wanted = np.isin(ids, needed)
            if wanted.any():
                y, x = differences(d[8])[wanted], differences(d[9])[wanted]
                result += zip(ids[wanted].tolist(), ((x * step + lon) / 1e9).tolist(), ((y * step + lat) / 1e9).tolist())
    return result


def main(target):
    global needed
    start = time.time()
    work = blocks(path)
    ways, relations, nodes = [], [], []
    for w, r, n in run(aeroways, work):
        ways += w
        relations += r
        nodes += n
    print(f"{len(work)} blocks, {len(ways)} ways, {len(relations)} relations, {len(nodes)} nodes, {time.time() - start:.0f} s")

    nodes_of = {number: way for number, _, way in ways}
    needed = {m for _, _, members in relations for m, kind, _ in members if kind == WAY} - set(nodes_of)
    if needed:
        for part in run(needed_ways, work):
            nodes_of.update(part)
    needed = np.array(sorted({n for way in nodes_of.values() for n in way}))
    place = {number: [x, y] for part in run(needed_nodes, work) for number, x, y in part}

    result = []

    def add(kind_of_geometry, number, found, parts):
        if any(parts):
            result.append({"kind": found["aeroway"], "geom": kind_of_geometry, "osm": number, "tags": found, "parts": parts,
                           "name": found.get("ref") or found.get("name")})
    for number, found, point in nodes:
        add("point", f"n{number}", found, [[point]])
    for number, found, way in ways:
        add("closed" if way and way[0] == way[-1] else "line", f"w{number}", found, [[place[n] for n in way if n in place]])
    for number, found, members in relations:
        add("rel", f"r{number}", found,
            [[place[n] for n in nodes_of[m] if n in place] for m, kind, _ in members if kind == WAY and m in nodes_of])
    with open(target, "w") as f:
        json.dump(result, f)
    print(f"{len(result)} features, {time.time() - start:.0f} s")


if __name__ == "__main__":
    path = sys.argv[1]
    main(sys.argv[2])
