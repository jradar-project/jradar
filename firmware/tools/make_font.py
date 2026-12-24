#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
"""Makes the fonts of the MCDU theme from Noto Sans Mono (SIL Open Font License):
capital letters, digits and signs only. Three codes behind them are arrows.
Usage: make_font.py  (writes src/ui/font_mcdu.c)
"""
import pathlib
from PIL import Image, ImageDraw, ImageFont

FONT = "/usr/share/fonts/noto/NotoSansMono-%s.ttf"
OUT = pathlib.Path(__file__).parent.parent / "src/ui/font_mcdu.c"
CHARS = [chr(c) for c in range(32, 96)] + ["\u2190", "\u2192", "\u2193"]  # ` a b
BPP = 2


def font(name, weight, size, advance):
    f = ImageFont.truetype(FONT % weight, size)
    ascent = -f.getbbox("H", anchor="ls")[1]
    data, glyphs = bytearray(), []
    for c in CHARS:
        x0, y0, x1, y1 = f.getbbox(c, anchor="ls")
        w, h = max(0, x1 - x0), max(0, y1 - y0)
        start = len(data)
        if c != " " and w and h:
            im = Image.new("L", (w, h))
            ImageDraw.Draw(im).text((-x0, -y0), c, font=f, fill=255, anchor="ls")
            bits = "".join(format(round(p / 255 * (2 ** BPP - 1)), f"0{BPP}b") for p in im.tobytes())
            bits += "0" * (-len(bits) % 8)
            data += bytes(int(bits[i:i + 8], 2) for i in range(0, len(bits), 8))
        else:
            w = h = 0
        shift = round((advance - f.getlength(c)) / 2)
        glyphs.append(f"{{{start}, {advance * 16}, {w}, {h}, {x0 + shift if w else 0}, {-y1 if h else 0}}}")
    lines = [", ".join(str(b) for b in data[i:i + 24]) for i in range(0, len(data), 24)]
    print(name, len(data), "bytes")
    return f"""
static const uint8_t {name}_bitmap[] = {{
    {(","+chr(10)+"    ").join(lines)}}};
static const lv_font_fmt_txt_glyph_dsc_t {name}_glyphs[] = {{
    {{0}},
    {(","+chr(10)+"    ").join(glyphs)}}};
static const lv_font_fmt_txt_cmap_t {name}_map[] = {{{{
    .range_start = 32, .range_length = {len(CHARS)}, .glyph_id_start = 1,
    .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY}}}};
static const lv_font_fmt_txt_dsc_t {name}_dsc = {{
    .glyph_bitmap = {name}_bitmap, .glyph_dsc = {name}_glyphs, .cmaps = {name}_map,
    .cmap_num = 1, .bpp = {BPP}}};
const lv_font_t {name} = {{
    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt,
    .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,
    .line_height = {ascent + 5}, .base_line = 4, .cap_height = {ascent},
    .static_bitmap = 1, .dsc = &{name}_dsc}};
"""


text = ("// SPDX-License-Identifier: OFL-1.1\n// Copyright 2022 The Noto Project Authors (https://github.com/notofonts/latin-greek-cyrillic)\n"
        "/* Made by tools/make_font.py from Noto Sans Mono, SIL Open Font License 1.1. */\n#include <lvgl.h>\n")
text += font("font_mcdu_big", "Medium", 18, 11) + font("font_mcdu_small", "Regular", 12, 7)
OUT.write_text(text)
