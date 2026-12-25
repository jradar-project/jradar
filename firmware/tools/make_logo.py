#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
"""Makes the logo for the first start from publish/logo.svg: a font with four glyphs, one for each
color. Drawn as labels, see src/ui/first_setup.cpp. Needs rsvg-convert, Pillow and the font
Montserrat, which comes with LVGL.
Usage: make_logo.py  (writes src/ui/font_logo.c)
"""
import io
import pathlib
import re
import subprocess
from PIL import Image, ImageDraw, ImageFont

WORK = pathlib.Path(__file__).parent.parent
SVG = next(p for p in (WORK.parent / "publish/logo.svg", WORK.parent / "docs/images/logo.svg") if p.exists())
FONT = WORK / ".pio/libdeps/release/lvgl/examples/xml_project/fonts/Montserrat-Medium.ttf"
OUT = WORK / "src/ui/font_logo.c"
SCALE = 0.92
HEIGHT = round(90 * SCALE)

svg = SVG.read_text()


def drawn(pattern):
    """The opacity of one element of the picture, without the empty border."""
    part = re.search(pattern, svg, re.S)[0]
    doc = f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 90 90">{part}</svg>'
    png = subprocess.run(["rsvg-convert", "-w", str(HEIGHT), "-h", str(HEIGHT)], input=doc.encode(),
                         capture_output=True, check=True).stdout
    return Image.open(io.BytesIO(png)).convert("RGBA").getchannel("A"), 0


def written(word):
    font = ImageFont.truetype(str(FONT), 56 * SCALE)
    im = Image.new("L", (330, HEIGHT))
    ImageDraw.Draw(im).text((20, 64 * SCALE), word, font=font, fill=255, anchor="ls")
    return im, round(font.getlength(word))


data, glyphs = bytearray(), []
for im, advance in (drawn(r"<g .*?</g>"), drawn(r"<path .*?/>"), written("j"), written("Radar")):
    x0, y0, x1, y1 = im.getbbox()
    bits = "".join(format(round(p / 17), "04b") for p in im.crop((x0, y0, x1, y1)).tobytes())
    bits += "0" * (-len(bits) % 8)
    left = x0 - (20 if advance else 0)
    glyphs.append(f"{{{len(data)}, {(advance or HEIGHT) * 16}, {x1 - x0}, {y1 - y0}, {left}, {HEIGHT - y1}}}")
    data += bytes(int(bits[i:i + 8], 2) for i in range(0, len(bits), 8))
lines = [", ".join(str(b) for b in data[i:i + 24]) for i in range(0, len(data), 24)]
new = ",\n    "
OUT.write_text(f"""// SPDX-License-Identifier: OFL-1.1
// Copyright 2024 The Montserrat.Git Project Authors (https://github.com/JulietaUla/Montserrat.git)
/* Made by tools/make_logo.py. The letters are from Montserrat, SIL Open Font License 1.1.
   a: rings, b: aircraft, c: "j", d: "Radar" */
#include <lvgl.h>

static const uint8_t bitmap[] = {{
    {new.join(lines)}}};
static const lv_font_fmt_txt_glyph_dsc_t glyphs[] = {{
    {{0}},
    {new.join(glyphs)}}};
static const lv_font_fmt_txt_cmap_t map[] = {{{{
    .range_start = 'a', .range_length = 4, .glyph_id_start = 1,
    .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY}}}};
static const lv_font_fmt_txt_dsc_t dsc = {{
    .glyph_bitmap = bitmap, .glyph_dsc = glyphs, .cmaps = map, .cmap_num = 1, .bpp = 4}};
const lv_font_t font_logo = {{
    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt,
    .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,
    .line_height = {HEIGHT}, .base_line = 0,
    .static_bitmap = 1, .dsc = &dsc}};
""")
print(len(data), "bytes", glyphs)
