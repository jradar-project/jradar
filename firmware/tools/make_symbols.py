#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
"""Draws the aircraft symbols as small smooth pictures and writes them to
src/ui/symbol_data.inc. 64 directions, of which 9 are stored: from north to
north-east. The others are the same pictures turned and mirrored.
Usage: make_symbols.py [PREVIEW.png]
"""
import math, pathlib, sys
from PIL import Image, ImageDraw

OUT = pathlib.Path(__file__).parent.parent / "src/ui/symbol_data.inc"
OVER, STEPS, STORED = 16, 64, 9


# Parts of a symbol: (right, ahead, right, ahead, width) is a line, a list of points
# an area. Pixels, ahead is the nose. All symbols are symmetrical.
def plane(k, body):  # for close ranges
    wing = [(0, 2.6), (7.2, -1.7), (7.2, -3.3), (0, -1.3)]
    tail = [(0, -4.9), (2.9, -6.6), (2.9, -7.6), (0, -6.7)]
    areas = [[(s * x * k, y * k) for x, y in part] for part in (wing, tail) for s in (1, -1)]
    return areas + [(0, 6.4 * k, 0, -6.6 * k, body)]


def cross(k, tail):  # for large ranges
    lines = [(0, 4.6, 0, -4.4, 1.25), (0, .9, -4, -1.1, 1.15), (0, .9, 4, -1.1, 1.15)]
    if tail:
        lines += [(0, -3.4, -1.9, -4.7, 1), (0, -3.4, 1.9, -4.7, 1)]
    return [tuple(v * k for v in line) for line in lines]


def arrow(k, half, nose, tail, notch):  # notch == tail: straight end
    return [[(0, nose * k), (half * k, tail * k), (0, notch * k), (-half * k, tail * k)]]


def disc(x, y, r):
    return [(x + r * math.cos(a), y + r * math.sin(a)) for a in (i * math.pi / 16 for i in range(32))]


ring = [(2.6 * math.cos(a), 2.6 * math.sin(a), 2.6 * math.cos(a + math.pi / 8), 2.6 * math.sin(a + math.pi / 8), 1)
        for a in (n * math.pi / 8 for n in range(16))] + [(0, -.3, 0, .3, 1.2)]

SYMBOLS = {
    # Close: up to 75 NM
    "PlaneHeavy": plane(1.38, 3), "PlaneLarge": plane(1, 2.1), "PlaneSmall": plane(.76, 1.7),
    "ArrowHeavy": arrow(1.4, 4.7, 7, -5.6, -5.6), "ArrowLarge": arrow(1, 5, 7, -6, -3), "ArrowSmall": arrow(.8, 5, 7, -6, -3),
    "Fast": arrow(1, 3.6, 7.5, -6, -4.4),
    "Light": [(0, 4.8, 0, -5.4, 1.7), (-6.6, 1.6, 6.6, 1.6, 1.9), (-2.6, -5.2, 2.6, -5.2, 1.4)],
    "Glider": [(0, 4, 0, -6.6, 1.2), (-10, .8, 10, .8, 1.3), (-2.2, -6.4, 2.2, -6.4, 1.1)],
    "Helicopter": [disc(0, 1.6, 2.9), (0, 1, 0, -8.4, 1.4), (-2, -8.4, 2, -8.4, 1.2), (-5.6, -4, 5.6, 7.2, 1), (5.6, -4, -5.6, 7.2, 1)],
    "Drone": [(-3.6, 0, 3.6, 0, 1.6), (0, -3.6, 0, 3.6, 1.6)],
    # Far
    "FarPlaneHeavy": cross(1.4, True), "FarPlaneLarge": cross(1, False), "FarPlaneSmall": cross(.72, False),
    "FarArrowHeavy": arrow(1.3, 2.7, 4.8, -4, -4), "FarArrowLarge": arrow(.95, 3.2, 4.8, -4.6, -1.6),
    "FarArrowSmall": arrow(.7, 3.2, 4.8, -4.6, -1.6), "FarHelicopter": ring,
}


def reach(shape):
    r = 0
    for part in shape:
        points, w = (part, 0) if isinstance(part, list) else ((part[:2], part[2:4]), part[4] / 2)
        r = max([r] + [math.hypot(*p) + w for p in points])
    return math.ceil(r - .3)


def picture(shape, step, half):
    n = 2 * half + 1
    im = Image.new("L", (n * OVER,) * 2)
    d, m, a = ImageDraw.Draw(im), n * OVER / 2, step * 2 * math.pi / STEPS
    s, c = math.sin(a), math.cos(a)
    at = lambda right, ahead: (m + OVER * (right * c + ahead * s), m + OVER * (right * s - ahead * c))
    for part in shape:
        if isinstance(part, list):
            d.polygon([at(*p) for p in part], fill=255)
            continue
        p, q, w = at(*part[:2]), at(*part[2:4]), part[4] * OVER / 2
        length = math.hypot(q[0] - p[0], q[1] - p[1])
        ox, oy = -(q[1] - p[1]) / length * w, (q[0] - p[0]) / length * w
        d.polygon([(p[0] + ox, p[1] + oy), (q[0] + ox, q[1] + oy), (q[0] - ox, q[1] - oy), (p[0] - ox, p[1] - oy)], fill=255)
        for e in (p, q):
            d.ellipse((e[0] - w, e[1] - w, e[0] + w, e[1] + w), fill=255)
    return im.resize((n, n), Image.BOX)


data, table = bytearray(), []
for name, shape in SYMBOLS.items():
    half = reach(shape)
    table.append((name, len(data), half))
    for step in range(STORED):
        v = [round(p / 17) for p in picture(shape, step, half).tobytes()]
        v += [0] * (len(v) % 2)
        data += bytes(a << 4 | b for a, b in zip(v[::2], v[1::2]))
lines = [", ".join(map(str, data[i:i + 24])) for i in range(0, len(data), 24)]
OUT.write_text("// SPDX-License-Identifier: GPL-3.0-or-later\n// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md\n"
               "// Made by tools/make_symbols.py. 4 bits for each pixel, 9 directions each.\n"
               "enum Picture : uint8_t { " + ", ".join(n for n, *_ in table) + ", kPictures };\n"
               "constexpr struct { uint16_t offset; uint8_t half; } kPicture[kPictures] = {\n    "
               + ", ".join(f"{{{o}, {h}}}" for _, o, h in table) + "};\n"
               "constexpr uint8_t kPixels[] = {\n    " + (",\n    ").join(lines) + "};\n")
print(len(data), "bytes,", ", ".join(f"{n} {2 * h + 1}" for n, _, h in table))
if len(sys.argv) > 1:
    im = Image.new("L", (16 * 27, len(SYMBOLS) * 27))
    for row, shape in enumerate(SYMBOLS.values()):
        for n in range(16):
            p = picture(shape, n * 4, 13)
            im.paste(p, (n * 27, row * 27))
    im.resize((im.width * 3, im.height * 3), 0).save(sys.argv[1])
