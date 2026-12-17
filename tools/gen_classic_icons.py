#!/usr/bin/env python3
"""Draws the folder, file and DS-card icons of the classic UI (32x32, 15 colours + transparent) and writes them as DS 4 bpp
sprite tiles and palettes to arm9/source/romBrowser/FileType/classicIcons.h.

The shapes are drawn at 8x with Pillow and shrunk with the alpha weighted, then quantised to 15 colours: no ramp from
the page colour to one accent (that left dark pixels in the corners), every icon has its own palette and looks the
same on every theme.

Run from the repository root: python tools/gen_classic_icons.py [preview.png]
"""
import sys
import numpy as np
from PIL import Image, ImageDraw

S = 8
N = 32


def rgb(h):
    h = h.lstrip("#")
    return tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))


def vgrad(draw, box, top, bottom, radius=0, corners=None):
    """A vertical gradient inside a rounded rectangle (box in 32 px units, scaled here)."""
    x0, y0, x1, y1 = [int(v * S) for v in box]
    mask = Image.new("L", (N * S, N * S), 0)
    md = ImageDraw.Draw(mask)
    md.rounded_rectangle((x0, y0, x1 - 1, y1 - 1), radius=int(radius * S), fill=255, corners=corners)
    grad = Image.new("RGBA", (N * S, N * S), (0, 0, 0, 0))
    gd = ImageDraw.Draw(grad)
    for y in range(y0, y1):
        t = (y - y0) / max(1, y1 - y0 - 1)
        col = tuple(int(top[i] + (bottom[i] - top[i]) * t) for i in range(3)) + (255,)
        gd.line((x0, y, x1, y), fill=col)
    return grad, mask


def paste(img, box, top, bottom, radius=0, corners=None):
    grad, mask = vgrad(None, box, top, bottom, radius, corners)
    img.paste(grad, (0, 0), mask)


def shrink(img):
    a = np.asarray(img).astype(np.float64)
    alpha = a[..., 3:4] / 255.0
    pre = a[..., :3] * alpha
    k = S
    h = a.shape[0] // k
    pre = pre.reshape(h, k, h, k, 3).mean(axis=(1, 3))
    al = alpha.reshape(h, k, h, k, 1).mean(axis=(1, 3))
    out = np.zeros((h, h, 4), dtype=np.uint8)
    ok = al[..., 0] > 0.5
    rgbv = np.where(al > 0, pre / np.maximum(al, 1e-6), 0)
    out[..., :3] = np.clip(rgbv, 0, 255).astype(np.uint8)
    out[..., 3] = np.where(ok, 255, 0)
    return Image.fromarray(out, "RGBA")


def folder():
    img = Image.new("RGBA", (N * S, N * S), (0, 0, 0, 0))
    # the back plate with its tab
    paste(img, (3, 6, 29, 27), rgb("#e3a21a"), rgb("#f0b52b"), 2.5)
    paste(img, (3, 4.5, 14, 11), rgb("#e3a21a"), rgb("#e9ac22"), 2.5, corners=(True, True, False, False))
    # the front plate, a little shorter, with a light top edge
    paste(img, (3, 11, 29, 28), rgb("#ffd966"), rgb("#ffb81f"), 2.5)
    d = ImageDraw.Draw(img)
    d.rounded_rectangle((3.6 * S, 11.4 * S, 28.4 * S, 12.6 * S), radius=int(0.6 * S), fill=rgb("#fff0b8") + (255,))
    # a quiet bottom edge
    d.rounded_rectangle((3 * S, 26.2 * S, 29 * S, 28 * S - 1), radius=int(1.2 * S), fill=rgb("#e59f0c") + (255,), corners=(False, False, True, True))
    return shrink(img)


def document():
    img = Image.new("RGBA", (N * S, N * S), (0, 0, 0, 0))
    paste(img, (6, 3, 26, 29), rgb("#9aa8c4"), rgb("#9aa8c4"), 2.2)          # outline
    paste(img, (7, 4, 25, 28), rgb("#ffffff"), rgb("#e4e9f3"), 1.6)          # the page
    d = ImageDraw.Draw(img)
    # the folded corner
    d.polygon([(18.5 * S, 3 * S), (26 * S, 10.5 * S), (26 * S, 12 * S), (20 * S, 12 * S), (18.5 * S, 10.5 * S)], fill=rgb("#9aa8c4") + (255,))
    d.polygon([(18.8 * S, 4.2 * S), (24.8 * S, 10.2 * S), (19.6 * S, 10.2 * S), (18.8 * S, 9.4 * S)], fill=rgb("#cdd6e8") + (255,))
    for i, w in enumerate((13, 13, 9)):
        y = 14.2 + i * 3.4
        d.rounded_rectangle((9.5 * S, y * S, (9.5 + w) * S, (y + 1.5) * S), radius=int(0.7 * S), fill=rgb("#aeb9d2") + (255,))
    return shrink(img)


def nds_card():
    img = Image.new("RGBA", (N * S, N * S), (0, 0, 0, 0))
    # the card: a rounded body with the cut corner of a DS game card
    body = [(7, 3), (25, 3), (27, 5), (27, 26), (25, 29), (7, 29), (5, 27), (5, 5)]
    m = Image.new("L", (N * S, N * S), 0)
    ImageDraw.Draw(m).polygon([(x * S, y * S) for x, y in body], fill=255)
    g = Image.new("RGBA", (N * S, N * S), (0, 0, 0, 0))
    gd = ImageDraw.Draw(g)
    for y in range(3 * S, 29 * S):
        t = (y - 3 * S) / (26 * S)
        gd.line((0, y, N * S, y), fill=(int(150 - 40 * t), int(160 - 40 * t), int(182 - 40 * t), 255))
    img.paste(g, (0, 0), m)
    d = ImageDraw.Draw(img)
    # the label, and two small screens on it
    d.rounded_rectangle((8 * S, 6 * S, 24 * S, 19.5 * S), radius=int(1.6 * S), fill=rgb("#f1f4fa") + (255,))
    d.rounded_rectangle((11.5 * S, 8 * S, 20.5 * S, 12.6 * S), radius=int(0.8 * S), fill=rgb("#4b5a7a") + (255,))
    d.rounded_rectangle((11.5 * S, 13.4 * S, 20.5 * S, 18 * S), radius=int(0.8 * S), fill=rgb("#6c7da0") + (255,))
    # the contacts at the bottom
    for i in range(6):
        x = 9.2 + i * 2.5
        d.rectangle((x * S, 23.5 * S, (x + 1.5) * S, 28 * S), fill=rgb("#e8c35a") + (255,))
    return shrink(img)


ICONS = [("folder", folder), ("file", document), ("nds", nds_card)]


def to_tiles(img):
    q = img.convert("RGB").quantize(colors=15, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    pal = q.getpalette()[:15 * 3]
    idx = np.asarray(q).astype(np.uint8) + 1
    idx[np.asarray(img)[..., 3] == 0] = 0
    colors = [(0, 0, 0)] + [tuple(pal[i * 3:i * 3 + 3]) for i in range(15)]
    # 32x32 as 16 tiles of 8x8 in the 1D sprite order, 4 bits a pixel
    data = bytearray()
    for ty in range(4):
        for tx in range(4):
            for y in range(8):
                for x in range(0, 8, 2):
                    a = idx[ty * 8 + y, tx * 8 + x]
                    b = idx[ty * 8 + y, tx * 8 + x + 1]
                    data.append(int(a) | (int(b) << 4))
    return bytes(data), colors, idx


def bgr555(c):
    r, g, b = c
    return (r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10)


def main():
    out = ["// Generated by tools/gen_classic_icons.py. Do not edit.", "#pragma once", "",
           "#include \"ClassicFileIcon.h\"", "", "static_assert(CLASSIC_ICON_COUNT == %d, \"icons.h and ClassicFileIcon.h differ\");" % len(ICONS), ""]
    gfx, pal = [], []
    previews = []
    for name, fn in ICONS:
        img = fn()
        data, colors, idx = to_tiles(img)
        gfx.append("    { // %s\n        %s\n    }," % (name, ", ".join("0x%02x" % b for b in data)))
        pal.append("    { %s }, // %s" % (", ".join("0x%04x" % (bgr555(c) | 0x8000 if i else 0) for i, c in enumerate(colors)), name))
        previews.append(Image.fromarray(np.asarray(img)))
    out.append("alignas(4) static const u8 sClassicIconGfx[CLASSIC_ICON_COUNT][512] =\n{\n" + "\n".join(gfx) + "\n};")
    out.append("")
    out.append("alignas(4) static const u16 sClassicIconPltt[CLASSIC_ICON_COUNT][16] =\n{\n" + "\n".join(pal) + "\n};")
    path = "arm9/source/romBrowser/FileType/classicIcons.h"
    open(path, "w", newline="\n").write("\n".join(out) + "\n")
    print("wrote", path)
    if len(sys.argv) > 1:
        sheet = Image.new("RGBA", (N * 5 * len(ICONS) * 2 // 2 * 2, N * 5 * 2), (0, 0, 0, 0))
        W = N * 5
        sheet = Image.new("RGB", (W * len(ICONS) * 2, W), (255, 255, 255))
        for i, im in enumerate(previews):
            big = im.resize((W, W), Image.NEAREST)
            for k, bg in enumerate(((246, 248, 242), (24, 20, 44))):
                tile = Image.new("RGB", (W, W), bg)
                tile.paste(big, (0, 0), big)
                sheet.paste(tile, ((i * 2 + k) * W, 0))
        sheet.save(sys.argv[1])
        print("preview", sys.argv[1])


main()
