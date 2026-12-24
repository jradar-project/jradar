#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
"""Builds the tables for the SD card from the raw data in firmware/card_raw:

  airports.bin  airports and runways (OurAirports, public domain)
  cities.bin    cities (GeoNames, CC BY 4.0)
  airlines.bin  airlines (VRS standing-data, CC0; radio names: Mictronics, ODC-By)
  aircraft.bin  aircraft by 24-bit address (Mictronics, ODC-By)
  routes.bin    departure and arrival by callsign (VRS standing-data, CC0)

Usage: tables.py [airports] [cities] [routes] [airlines] [aircraft]
Without names: airports, cities and routes. The others need indexedDB.zip of Mictronics, and the
program does not use their files yet. "airlines" also renews src/radar/airline_codes.hpp.
"tables.py demo": airports of Germany and Great Britain for the environment "demo".
Format: docs/CARD_FORMAT.md. All numbers are little-endian.
"""
import collections
import csv
import datetime
import io
import json
import math
import pathlib
import re
import struct
import sys
import tarfile
import unicodedata
import zipfile
import zlib

WORK = pathlib.Path(__file__).resolve().parent.parent.parent
RAW, OUT = WORK / "card_raw", WORK / "card_files"
TODAY = int(datetime.date.today().strftime("%Y%m%d"))
VERSION = 1

GERMAN = str.maketrans({"ä": "ae", "ö": "oe", "ü": "ue", "Ä": "Ae", "Ö": "Oe", "Ü": "Ue", "ß": "ss"})
SPECIAL = str.maketrans({"ø": "o", "Ø": "O", "æ": "ae", "Æ": "AE", "ł": "l", "Ł": "L", "đ": "d", "Đ": "D",
                         "ð": "d", "Ð": "D", "þ": "th", "Þ": "Th", "ı": "i", "œ": "oe", "Œ": "OE", "ß": "ss",
                         "’": "'", "‘": "'", "ʻ": "'", "–": "-", "ə": "a", "Ə": "A"})


def fold(s):
    """Letters without accents; characters of other scripts disappear."""
    s = unicodedata.normalize("NFKD", s.translate(SPECIAL))
    return "".join(c for c in s if ord(c) < 128)


def plain(s):
    """Text for the display, which only has ASCII letters."""
    return re.sub(r"\s+", " ", fold(s.translate(GERMAN))).strip()


def key_forms(s):
    """Spellings for the search: MUENCHEN and MUNCHEN."""
    forms = []
    for t in (fold(s.translate(GERMAN)), fold(s)):
        t = re.sub(r"[^A-Z0-9]+", " ", t.upper()).strip()
        if t and t not in forms:
            forms.append(t)
    return forms


class Text:
    """Zero terminated strings, every different text once."""

    def __init__(self):
        self.data, self.known = bytearray(), {}

    def add(self, *parts):
        b = b"".join(p.encode("ascii") + b"\0" for p in parts)
        if b not in self.known:
            self.known[b] = len(self.data)
            self.data += b
        return self.known[b]


def write(name, magic, header, sections):
    """header: numbers after the common part; each section adds offset and count."""
    offset, body, fields = 64, bytearray(), []
    for data, count in sections:
        while (offset + len(body)) % 16:
            body.append(0)
        fields += [offset + len(body), count]
        body += data
    head = struct.pack("<4sHHII", magic, VERSION, 64, TODAY, zlib.crc32(body))
    head += struct.pack(f"<{len(header) + len(fields)}I", *header, *fields)
    assert len(head) <= 64, len(head)
    OUT.mkdir(exist_ok=True)
    (OUT / name).write_bytes(head.ljust(64, b"\0") + body)
    print(f"{name}: {(64 + len(body)) / 1e6:.2f} MB,", ", ".join(str(c) for _, c in sections))


AREA = None  # south, west, north, east: only this part, for a demo


def places(name, kind, rows, runways=()):
    """rows: dicts with lat, lon, texts, code1, code2, rank, value, extra, count, keys."""
    def cell(r):
        return min(179, int(r["lat"] + 90)) * 360 + min(359, int(r["lon"] + 180))
    rows.sort(key=lambda r: (cell(r), -r["rank"]))
    text, records, keys = Text(), bytearray(), set()
    starts = [0] * (180 * 360 + 1)
    for i, r in enumerate(rows):
        starts[cell(r) + 1] += 1
        records += struct.pack("<iiII4s3sBIHH", round(r["lat"] * 1e5), round(r["lon"] * 1e5), text.add(*r["texts"]),
                               r["value"], r["code1"].encode(), r["code2"].encode(), r["rank"], r["extra"], r["count"], r.get("size", 0))
        for k, how in r["keys"]:
            keys.add((k[:10], how, -r["rank"], i))
    for i in range(1, len(starts)):
        starts[i] += starts[i - 1]
    # The best kind of match is enough for each place and key.
    best = {}
    for k, how, rank, i in keys:
        if (k, i) not in best or how < best[k, i][0]:
            best[k, i] = (how, rank)
    ordered = sorted((k, how, rank, i) for (k, i), (how, rank) in best.items())
    key_data = b"".join(struct.pack("<10sBBI", k.encode(), how, -rank, i) for k, how, rank, i in ordered)
    write(name, b"CYDP", [kind], [(struct.pack(f"<{len(starts)}I", *starts), len(starts)), (bytes(records), len(rows)),
                                  (key_data, len(ordered)), (bytes(text.data), len(text.data)),
                                  (b"".join(runways), len(runways))])


def word_keys(s, first, later, skip=()):
    for form in key_forms(s):
        words = form.split()
        yield form, first
        for n in range(1, len(words)):
            if len(words[n]) >= 3 and words[n] not in skip:
                yield " ".join(words[n:]), later


def number(s):
    return float(s) if s not in ("", None) else None


def runway_records():
    """airport id -> list of records. Ends that are missing are estimated."""
    result, estimated = collections.defaultdict(list), 0
    with open(RAW / "runways.csv", encoding="utf-8") as f:
        for r in csv.DictReader(f):
            length = number(r["length_ft"])
            if r["closed"] == "1" or not length or length < 800 or r["le_ident"].startswith("H"):
                continue
            ends = [number(r[k]) for k in ("le_latitude_deg", "le_longitude_deg", "he_latitude_deg", "he_longitude_deg")]
            heading = number(r["le_heading_degT"])
            m = re.match(r"(\d\d?)", r["le_ident"])
            if heading is None and m:
                heading = int(m[1]) * 10 % 360  # magnetic, good enough for a line
            result[r["airport_ref"]].append((ends, heading, length, r["le_ident"][:3], r["he_ident"][:3], number(r["width_ft"]) or 0))
    return result


def runway_bytes(airport, entry):
    ends, heading, length, le, he, width = entry
    guessed = 0
    lat, lon = float(airport["latitude_deg"]), float(airport["longitude_deg"])
    if any(e is None for e in ends) or max(abs(ends[0] - lat), abs(ends[2] - lat)) > 0.3:
        if heading is None:
            return None
        half = length / 6076.12 / 2 / 60
        dy = half * math.cos(math.radians(heading))
        dx = half * math.sin(math.radians(heading)) / max(0.05, math.cos(math.radians(lat)))
        ends, guessed = [lat - dy, lon - dx, lat + dy, lon + dx], 1
    return struct.pack("<iiiiHB3s3sB2x", *(round(e * 1e5) for e in ends), min(65535, int(length)), guessed, le.encode("ascii", "replace"),
                       he.encode("ascii", "replace"), min(255, int(width)))


def airports():
    by_airport = runway_records()
    rows, runways, guessed = [], [], 0
    size = {"large_airport": 3, "medium_airport": 2, "small_airport": 1}
    flights = collections.Counter(s for r in vrs(r"routes/schema-01/.*\.csv$") for s in r["AirportCodes"].split("-"))
    skip = {"AIRPORT", "INTERNATIONAL", "AIRFIELD", "FIELD", "REGIONAL", "MUNICIPAL", "AIR", "BASE", "THE", "AND"}
    with open(RAW / "airports.csv", encoding="utf-8") as f:
        for r in csv.DictReader(f):
            icao = r["icao_code"] if re.fullmatch("[A-Z]{4}", r["icao_code"]) else ""
            iata = r["iata_code"] if re.fullmatch("[A-Z0-9]{3}", r["iata_code"]) else ""
            if AREA and not (AREA[0] <= float(r["latitude_deg"]) <= AREA[2] and AREA[1] <= float(r["longitude_deg"]) <= AREA[3]):
                continue
            if r["type"] not in size or (r["type"] == "small_airport" and not icao):
                continue
            first = len(runways)
            for entry in sorted(by_airport.get(r["id"], []), key=lambda e: -e[2])[:12]:
                b = runway_bytes(r, entry)
                if b:
                    runways.append(b)
                    guessed += b[18]
            keys = [(c, 0) for c in (icao, iata) if c]
            keys += word_keys(r["name"], 1, 2, skip)
            keys += word_keys(r["municipality"], 1, 2)
            for word in r["keywords"].split(","):
                keys += [(k, 2) for k in key_forms(word) if 2 < len(k)]
            code = icao or (r["ident"] if re.fullmatch("[A-Z0-9-]{3,4}", r["ident"]) else "")
            rows.append({"lat": float(r["latitude_deg"]), "lon": float(r["longitude_deg"]),
                         "texts": (plain(r["name"])[:60], plain(r["municipality"])[:40]), "code1": code, "code2": iata,
                         "rank": min(255, size[r["type"]] * 30 + int(math.log2(flights[icao] + 1) * 11)), "size": size[r["type"]],
                         "value": int(float(r["elevation_ft"] or 0)) & 0xFFFFFFFF, "extra": first,
                         "count": len(runways) - first, "keys": keys})
    places("airports.bin", 1, rows, runways)
    print(f"  runways with estimated ends: {guessed}")


def cities():
    rows = []
    with zipfile.ZipFile(RAW / "cities5000.zip") as z:
        for line in io.TextIOWrapper(z.open("cities5000.txt"), "utf-8"):
            c = line.rstrip("\n").split("\t")
            name, others, population = c[1], c[3], int(c[14])
            if c[7] in ("PPLX", "PPLH", "PPLQ", "PPLW") or population <= 0:  # districts, abandoned places
                continue
            keys = list(word_keys(name, 1, 2))
            if population >= 50000:  # Muenchen, Koeln, Wien ...
                for o in others.split(","):
                    letters = [ch for ch in o if ch.isalpha()]
                    if letters and all(ord(ch) < 0x250 for ch in letters) and len(o) > 2:
                        keys += [(k, 3) for k in key_forms(o)]
            rows.append({"lat": float(c[4]), "lon": float(c[5]), "texts": (plain(name)[:40] or plain(c[2])[:40],),
                         "code1": "", "code2": c[8][:2], "rank": min(255, int(math.log2(population + 1) * 10)),
                         "value": population, "extra": 0, "count": 0, "keys": keys})
    places("cities.bin", 0, rows)


def vrs(path):
    """CSV rows of all files of the VRS archive whose name matches."""
    with tarfile.open(RAW / "vrs.tar.gz") as t:
        for m in t:
            if m.isfile() and re.search(path, m.name):
                yield from csv.DictReader(io.TextIOWrapper(t.extractfile(m), "utf-8-sig"))


def mictronics(name):
    with zipfile.ZipFile(RAW / "indexedDB.zip") as z:
        return json.loads(z.read(name))


def airlines():
    radio = mictronics("operators.json")
    found = {}
    for r in vrs(r"airlines/schema-01/airlines\.csv$"):
        if re.fullmatch("[A-Z]{3}", r["ICAO"]):
            found[r["ICAO"]] = (plain(r["Name"])[:40], r["IATA"] if re.fullmatch("[A-Z0-9]{2}", r["IATA"]) else "")
    for code, (name, _, _) in radio.items():
        if re.fullmatch("[A-Z]{3}", code):
            found.setdefault(code, (plain(name)[:40], ""))
    text, data = Text(), bytearray()
    for code in sorted(found):
        name, iata = found[code]
        call = plain(radio[code][2])[:24] if code in radio else ""
        data += struct.pack("<4s2sHI", code.encode(), iata.encode(), 0, text.add(name, call))
    write("airlines.bin", b"CYDL", [], [(bytes(data), len(found)), (bytes(text.data), len(text.data))])

    firmware_codes(found)


# Companies that also fly under the flight numbers of another one. By hand, not
# from a source.
SISTERS = {"LH": ["CLH"], "U2": ["EJU", "EZS"], "BA": ["CFE", "SHT"], "FR": ["RUK", "MAY"], "W6": ["WMT", "WUK"]}


def firmware_codes(found):
    """The part for the firmware: flight number to callsign. Airlines with more
    known routes come first, at most 3 for each code."""
    flights = collections.Counter(r["Callsign"][:3] for r in vrs(r"routes/schema-01/.*\.csv$"))
    by_iata = collections.defaultdict(list)
    for code, (_, iata) in found.items():
        if re.search("[A-Z]", iata):
            by_iata[iata].append(code)
    entries = []
    for iata in sorted(by_iata):
        codes = sorted(by_iata[iata], key=lambda c: (-flights[c], c))
        codes = [c for c in codes if flights[c]] or codes[:1]
        codes = codes[:1] + [c for c in SISTERS.get(iata, []) + codes[1:] if c != codes[0]]
        entries += [f'"{iata}{c}"' for c in dict.fromkeys(codes[:3])]
    text = ("// SPDX-License-Identifier: GPL-3.0-or-later\n// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md\n"
            "// Generated by tools/card/tables.py from VRS standing-data (CC0).\n"
            "// IATA code (2) and callsign prefix (3), sorted by IATA code.\n"
            "#pragma once\n\nconstexpr char kAirlineCodes[][6] = {\n")
    for i in range(0, len(entries), 9):
        text += "    " + ", ".join(entries[i:i + 9]) + ",\n"
    (WORK / "src/radar/airline_codes.hpp").write_text(text + "};\n")
    print(f"  firmware: {len(by_iata)} codes, {len(entries)} entries")


def aircraft():
    types = mictronics("types.json")
    codes = sorted(types)
    text, type_data = Text(), bytearray()
    for c in codes:
        name, klass, wake = types[c]
        type_data += struct.pack("<4s3scI", c.encode(), klass.encode()[:3], (wake or " ").encode()[:1], text.add(plain(name)[:40]))
    index = {c: i for i, c in enumerate(codes)}
    entries = {}
    for address, (_, kind, _, _, serial, year) in mictronics("aircrafts.json").items():
        if not re.fullmatch("[0-9A-F]{6}", address):
            continue
        y = int(year[:4]) - 1900 if re.match(r"(19|20)\d\d", year or "") else 0
        t = index.get(kind, 0xFFFF)
        serial = plain(serial or "")
        if t != 0xFFFF or y:
            entries[int(address, 16)] = (y if 0 < y < 200 else 0, t, serial if len(serial) <= 10 else "")
    data = b"".join(struct.pack("<IH10s", a | y << 24, t, s.encode()) for a, (y, t, s) in sorted(entries.items()))
    write("aircraft.bin", b"CYDX", [], [(data, len(entries)), (bytes(type_data), len(codes)), (bytes(text.data), len(text.data))])


def routes():
    text, airport_data, index = Text(), bytearray(), {}
    known = {r["Code"]: r for r in vrs(r"airports/schema-01/.*\.csv$")}
    found, unknown, long = {}, 0, 0
    for r in vrs(r"routes/schema-01/.*\.csv$"):
        stops = r["AirportCodes"].split("-")
        if len(r["Callsign"]) > 8 or len(stops) < 2 or any(s not in known for s in stops):
            unknown += 1
            continue
        if len(stops) > 4:  # keep the start, the first stops and the end
            long += 1
            stops = stops[:3] + stops[-1:]
        found[r["Callsign"]] = stops
    for code in sorted({s for stops in found.values() for s in stops}):
        r = known[code]
        index[code] = len(index)
        airport_data += struct.pack("<4siiI", (r["ICAO"] or code)[:4].encode(), round(float(r["Latitude"]) * 1e5), round(float(r["Longitude"]) * 1e5),
                                    text.add(plain(r["Name"])[:60], plain(r["Location"])[:40]))
    data = bytearray()
    for call in sorted(found):
        numbers = [index[s] for s in found[call]]
        data += struct.pack("<8s4H", call.encode(), *(numbers + [0xFFFF] * 4)[:4])
    write("routes.bin", b"CYDR", [], [(bytes(data), len(found)), (bytes(airport_data), len(index)), (bytes(text.data), len(text.data))])
    print(f"  left out: {unknown}, shortened: {long}")


if __name__ == "__main__":
    if sys.argv[1:] == ["demo"]:  # airports of Germany and Great Britain
        AREA = (47, -9, 61, 15.5)
        OUT = OUT / "demo"
        OUT.mkdir(parents=True, exist_ok=True)
        airports()
        sys.exit()
    jobs = {"airports": airports, "cities": cities, "airlines": airlines, "aircraft": aircraft, "routes": routes}
    for job in sys.argv[1:] or ("airports", "cities", "routes"):
        jobs[job]()
