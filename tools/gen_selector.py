#!/usr/bin/env python3
"""Draws the pieces of the rounded selection bar used by the sheets and the
cheats and recents lists, as one 64x32 4bpp image that grit turns into tiles.

The 1024 bytes hold three sprites in 1D mapping order:
  bytes   0..255  left cap, 16x32
  bytes 256..511  right cap, 16x32
  bytes 512..1023 flat middle, 32x32
The bar is 24 rows tall. Palette indices (filled in at draw time):
  0 transparent, 1..6 the bar's edge over the surface (1/7 to 6/7 covered),
  7 the bar, 8 the bar's top sheen.
"""
import sys
from PIL import Image

H = 24
R = 7.0          # corner radius
SS = 8           # supersampling

def coverage_left(px, py):
    # left cap: rounded corners on the left, bar continues right
    n = 0
    for sy in range(SS):
        for sx in range(SS):
            x = px + (sx + 0.5) / SS
            y = py + (sy + 0.5) / SS
            if y >= H:
                continue
            cx = x
            if cx < R and y < R:
                inside = (cx - R) ** 2 + (y - R) ** 2 <= R * R
            elif cx < R and y > H - R:
                inside = (cx - R) ** 2 + (y - (H - R)) ** 2 <= R * R
            else:
                inside = True
            n += inside
    return n / (SS * SS)

def index_for(cov, row):
    if cov <= 0.04:
        return 0
    if cov >= 0.96:
        return 8 if row == 0 else 7
    return max(1, min(6, round(cov * 7)))

def piece(kind, w):
    tiles = []
    pix = [[0] * w for _ in range(32)]
    for y in range(32):
        for x in range(w):
            if kind == 'left':
                cov = coverage_left(x, y)
            elif kind == 'right':
                cov = coverage_left(w - 1 - x, y)
            else:
                cov = 1.0 if y < H else 0.0
            pix[y][x] = index_for(cov, y)
    # 1D order: row-major tiles of the sprite
    for ty in range(4):
        for tx in range(w // 8):
            tiles.append([[pix[ty * 8 + yy][tx * 8 + xx] for xx in range(8)] for yy in range(8)])
    return tiles

tiles = piece('left', 16) + piece('right', 16) + piece('flat', 32)
assert len(tiles) == 32
img = Image.new('P', (64, 32))
img.putpalette([0, 0, 0] + sum(([k * 30, k * 30, k * 30] for k in range(1, 9)), []) + [255, 0, 255] * 7)
for i, t in enumerate(tiles):
    ox, oy = (i % 8) * 8, (i // 8) * 8
    for yy in range(8):
        for xx in range(8):
            img.putpixel((ox + xx, oy + yy), t[yy][xx])
img.save(sys.argv[1])
