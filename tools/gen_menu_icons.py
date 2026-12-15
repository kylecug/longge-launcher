#!/usr/bin/env python3
"""Draws the 16x16 coverage-level icons of the settings sheet's newer entries
(auto start, key sounds, hidden games) into arm9/gfx, in the format of the hand-made
ones: a 16 grey palette where index n is coverage n/15, mapped at runtime onto a
background to foreground ramp. Shapes are drawn at 8x and averaged down.
"""
from PIL import Image, ImageDraw

S = 8  # supersampling
N = 16 * S

def finish(img, name):
    small = img.resize((16, 16), Image.BOX)
    out = Image.new("P", (16, 16))
    out.putpalette(sum(([round(i * 255 / 15)] * 3 for i in range(16)), []) + [0] * (256 - 16) * 3)
    out.putdata([round(v * 15 / 255) for v in list(small.getdata())])
    out.save(f"arm9/gfx/{name}.png")

def p(x, y):
    return (x * S, y * S)

# auto start: a play triangle in a ring
img = Image.new("L", (N, N), 0)
d = ImageDraw.Draw(img)
d.ellipse([p(1.5, 1.5), p(14.5, 14.5)], outline=255, width=int(1.6 * S))
d.polygon([p(6.3, 4.9), p(6.3, 11.1), p(11.2, 8)], fill=255)
finish(img, "autoStartIcon")

# key sounds: a speaker with two waves
img = Image.new("L", (N, N), 0)
d = ImageDraw.Draw(img)
d.polygon([p(1.5, 6), p(4.5, 6), p(8, 2.8), p(8, 13.2), p(4.5, 10), p(1.5, 10)], fill=255)
d.arc([p(6.5, 5), p(12, 11)], -55, 55, fill=255, width=int(1.5 * S))
d.arc([p(6.5, 2.2), p(15, 13.8)], -55, 55, fill=255, width=int(1.5 * S))
finish(img, "soundIcon")

# hidden games: an eye with a slash through it
img = Image.new("L", (N, N), 0)
d = ImageDraw.Draw(img)
d.ellipse([p(1, 4), p(15, 12)], outline=255, width=int(1.5 * S))
d.ellipse([p(5.8, 5.8), p(10.2, 10.2)], fill=255)
d.line([p(2.5, 2.5), p(13.5, 13.5)], fill=0, width=int(3.2 * S))
d.line([p(2.5, 2.5), p(13.5, 13.5)], fill=255, width=int(1.5 * S))
finish(img, "hiddenIcon")
