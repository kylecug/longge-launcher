#!/usr/bin/env python3
"""Draws the top-screen clock's digits (0-9 and a colon) into arm9/gfx/clockDigits.png.

One 16x32 cell per glyph, stacked top to bottom, so grit's tile order matches 1D sprite
mapping and glyph n starts at tile n * 8. Pixel values are coverage levels: 0 is empty,
1 to 15 run from the edge of a stroke to its middle, which the launcher maps onto a
palette row going from the background colour to the text colour.

Font: Inter Display Medium (SIL Open Font License 1.1), https://rsms.me/inter/
"""
import sys
from PIL import Image, ImageDraw, ImageFont

FONT = "/usr/share/fonts/opentype/inter/InterDisplay-Medium.otf"
SIZE = 26
CELL_W, CELL_H = 16, 32
GLYPHS = "0123456789:"
BASELINE = 25  # glyph bottoms sit here, the top of the cell is left for the ascent

font = ImageFont.truetype(FONT, SIZE)
out = Image.new("P", (CELL_W, CELL_H * len(GLYPHS)), 0)
out.putpalette(sum(([v * 17] * 3 for v in range(16)), []))
for i, ch in enumerate(GLYPHS):
    big = Image.new("L", (CELL_W * 4, CELL_H * 4), 0)
    d = ImageDraw.Draw(big)
    f4 = ImageFont.truetype(FONT, SIZE * 4)
    bbox = f4.getbbox(ch, anchor="ls")
    w = bbox[2] - bbox[0]
    x = (CELL_W * 4 - w) // 2 - bbox[0]
    d.text((x, BASELINE * 4), ch, font=f4, fill=255, anchor="ls")
    small = big.resize((CELL_W, CELL_H), Image.LANCZOS)
    for y in range(CELL_H):
        for xx in range(CELL_W):
            c = small.getpixel((xx, y))
            level = min(15, round(c * 15 / 255))
            out.putpixel((xx, i * CELL_H + y), level)
out.save(sys.argv[1] if len(sys.argv) > 1 else "arm9/gfx/clockDigits.png")
