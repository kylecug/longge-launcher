#!/usr/bin/env python3
"""Draws the built-in 32x32 icons for files that open in an emulator, the text reader or
the picture viewer, and writes them as DS 4 bpp sprite tiles and palettes to
arm9/source/romBrowser/FileType/systemIcons.h.

Every system gets the same rounded cartridge, in a colour of its own with its short name
on the label, so a folder of mixed roms reads at a glance. The artwork is original: plain
shapes and the system's abbreviation, no logos.

Run from the repository root: python3 tools/gen_system_icons.py [preview.png]
"""
import sys
from PIL import Image, ImageDraw, ImageFont

FONT_BOLD = "/usr/share/fonts/opentype/inter/Inter-Bold.otf"
FONT_SEMI = "/usr/share/fonts/opentype/inter/Inter-SemiBold.otf"
S = 8  # supersampling

# name, extensions, body colour, label colour, text colour, label text, shape
SYSTEMS = [
    ("gba",  ["gba", "agb"],              "#4b3fb3", "#2c2575", "#ffffff", "GBA",  "wide"),
    ("gb",   ["gb", "sgb"],               "#a7a9ad", "#4f5a4a", "#e6f0c8", "GB",   "cart"),
    ("gbc",  ["gbc", "cgb"],              "#7a4fd0", "#3d2780", "#ffffff", "GBC",  "cart"),
    ("nes",  ["nes", "fds", "unf"],       "#c9c5bc", "#c0392b", "#ffffff", "NES",  "tall"),
    ("sfc",  ["sfc", "smc"],              "#8e8ba3", "#4a4766", "#ffffff", "SFC",  "wide"),
    ("md",   ["md", "gen", "smd", "32x"], "#27272c", "#b8202a", "#ffffff", "MD",   "tall"),
    ("sms",  ["sms"],                     "#1f1f24", "#d22d2d", "#ffffff", "SMS",  "tall"),
    ("gg",   ["gg"],                      "#24365f", "#121c36", "#7fd3ff", "GG",   "cart"),
    ("sg",   ["sg", "sc"],                "#7b2232", "#45111b", "#ffd2d8", "SG",   "cart"),
    ("ws",   ["ws"],                      "#d8d7cf", "#5d6470", "#ffffff", "WS",   "cart"),
    ("wsc",  ["wsc", "pc2"],              "#2b78c9", "#173f6e", "#ffffff", "WSC",  "cart"),
    ("ngp",  ["ngp"],                     "#3a3b42", "#1d1d22", "#e8e8e8", "NGP",  "cart"),
    ("ngpc", ["ngc", "ngpc"],             "#b8322f", "#6b1715", "#ffffff", "NGPC", "cart"),
    ("pce",  ["pce", "sgx"],              "#ece7db", "#e2761b", "#ffffff", "PCE",  "card"),
    ("sv",   ["sv"],                      "#55623d", "#2d3520", "#e8f0c0", "SV",   "cart"),
    ("a26",  ["a26"],                     "#6d4a2a", "#20181a", "#f0a040", "2600", "tall"),
    ("a78",  ["a78"],                     "#2f2f33", "#a0742c", "#ffffff", "7800", "tall"),
    ("col",  ["col", "cv"],               "#2c4b8d", "#132344", "#ffffff", "CV",   "tall"),
    ("intv", ["int"],                     "#8a6d2f", "#3e3015", "#fff2d0", "INTV", "tall"),
    ("txt",  ["txt"],                     None, None, None, None, "text"),
    ("img",  ["bmp", "jpg", "jpeg", "png"], None, None, None, None, "image"),
    ("unknown", [],                       None, None, None, None, "unknown"),
]


def hexrgb(h):
    h = h.lstrip("#")
    return tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))


def shade(rgb, f):
    if f < 1:
        return tuple(int(c * f) for c in rgb)
    return tuple(int(c + (255 - c) * (f - 1)) for c in rgb)


def fit_font(text, width, start):
    size = start
    while size > 6:
        font = ImageFont.truetype(FONT_BOLD if len(text) <= 3 else FONT_SEMI, size * S)
        l, t, r, b = font.getbbox(text)
        if r - l <= width * S:
            return font
        size -= 0.5
    return ImageFont.truetype(FONT_SEMI, 6 * S)


def draw_cart(d, shape, body, label, textc, text):
    body = hexrgb(body)
    label = hexrgb(label)
    textc = hexrgb(textc)
    outline = shade(body, 0.55)
    hi = shade(body, 1.18)
    if shape == "cart":      # handheld cart: square-ish with a cut corner
        box = (3, 2, 29, 30)
    elif shape == "tall":    # console cart: taller and narrower top grip
        box = (3, 1, 29, 31)
    elif shape == "wide":    # wide cart
        box = (2, 4, 30, 29)
    else:                    # card (HuCard): thin wide card
        box = (2, 7, 30, 26)
    x0, y0, x1, y1 = [v * S for v in box]
    r = 3 * S if shape != "card" else 2 * S
    d.rounded_rectangle((x0, y0, x1, y1), r, fill=outline)
    d.rounded_rectangle((x0 + S, y0 + S, x1 - S, y1 - S), r - S, fill=body)
    # top highlight
    d.rounded_rectangle((x0 + S, y0 + S, x1 - S, y0 + 3 * S), S, fill=hi)
    if shape == "cart":
        # cut top-right corner like a handheld cart
        d.polygon([(x1 - 5 * S, y0 - S), (x1 + S, y0 - S), (x1 + S, y0 + 5 * S)], fill=(0, 0, 0, 0))
        d.line([(x1 - 5 * S, y0), (x1, y0 + 5 * S)], fill=outline, width=S)
    if shape == "tall":
        # grip ridges at the top
        for i in range(2):
            yy = y0 + (4 + i * 2) * S
            d.line([(x0 + 4 * S, yy), (x1 - 4 * S, yy)], fill=shade(body, 0.8), width=S)
    # label
    if shape == "card":
        lab = (x0 + 2 * S, y0 + 4 * S, x1 - 2 * S, y1 - 3 * S)
    elif shape == "tall":
        lab = (x0 + 2 * S, y0 + 10 * S, x1 - 2 * S, y1 - 3 * S)
    elif shape == "wide":
        lab = (x0 + 2 * S, y0 + 5 * S, x1 - 2 * S, y1 - 3 * S)
    else:
        lab = (x0 + 2 * S, y0 + 8 * S, x1 - 2 * S, y1 - 3 * S)
    d.rounded_rectangle(lab, 2 * S, fill=label)
    return (tuple(v / S for v in lab), text, textc)


def draw_text_doc(d):
    paper = (238, 236, 228)
    edge = (120, 116, 108)
    x0, y0, x1, y1 = 6 * S, 2 * S, 26 * S, 30 * S
    fold = 7 * S
    d.polygon([(x0, y0), (x1 - fold, y0), (x1, y0 + fold), (x1, y1), (x0, y1)], fill=edge)
    d.polygon([(x0 + S, y0 + S), (x1 - fold - S // 2, y0 + S), (x1 - S, y0 + fold + S // 2), (x1 - S, y1 - S), (x0 + S, y1 - S)], fill=paper)
    d.polygon([(x1 - fold, y0), (x1 - fold, y0 + fold), (x1, y0 + fold)], fill=(200, 196, 186))
    for i, w in enumerate([12, 14, 10, 14, 13, 8]):
        yy = (10 + i * 3) * S
        d.rounded_rectangle((x0 + 3 * S, yy, x0 + (3 + w) * S, yy + S + S // 2), S // 2, fill=(95, 105, 130))


def draw_unknown_doc(d):
    """A blank grey page with a question mark: a file the launcher cannot open. Kept apart from
    the text icon, which is a white page with lines of text."""
    paper = (186, 192, 204)
    edge = (84, 92, 110)
    ink = (60, 68, 88)
    x0, y0, x1, y1 = 6 * S, 2 * S, 26 * S, 30 * S
    fold = 7 * S
    d.polygon([(x0, y0), (x1 - fold, y0), (x1, y0 + fold), (x1, y1), (x0, y1)], fill=edge)
    d.polygon([(x0 + S, y0 + S), (x1 - fold - S // 2, y0 + S), (x1 - S, y0 + fold + S // 2), (x1 - S, y1 - S), (x0 + S, y1 - S)], fill=paper)
    d.polygon([(x1 - fold, y0), (x1 - fold, y0 + fold), (x1, y0 + fold)], fill=(140, 148, 164))
    # the question mark: a hook, a stem and a dot
    cx, cy, r = 16 * S, 14 * S, 4 * S
    w = int(2.2 * S)
    d.arc((cx - r, cy - r, cx + r, cy + r), 180, 450, fill=ink, width=w)
    d.line([(cx, cy + r - S // 2), (cx, cy + r + 2 * S)], fill=ink, width=w)
    d.ellipse((cx - int(1.2 * S), 25 * S - int(1.2 * S), cx + int(1.2 * S), 25 * S + int(1.2 * S)), fill=ink)


def draw_image_doc(d):
    frame = (70, 80, 100)
    x0, y0, x1, y1 = 2 * S, 5 * S, 30 * S, 27 * S
    d.rounded_rectangle((x0, y0, x1, y1), 3 * S, fill=frame)
    d.rounded_rectangle((x0 + 2 * S, y0 + 2 * S, x1 - 2 * S, y1 - 2 * S), 2 * S, fill=(120, 190, 235))
    d.ellipse((20 * S, 9 * S, 25 * S, 14 * S), fill=(255, 214, 90))
    d.polygon([(4 * S, 25 * S), (12 * S, 13 * S), (19 * S, 25 * S)], fill=(60, 150, 90))
    d.polygon([(13 * S, 25 * S), (20 * S, 16 * S), (28 * S, 25 * S)], fill=(40, 115, 75))


def render(entry):
    name, exts, body, label, textc, text, shape = entry
    big = Image.new("RGBA", (32 * S, 32 * S), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    info = None
    if shape == "text":
        draw_text_doc(d)
    elif shape == "image":
        draw_image_doc(d)
    elif shape == "unknown":
        draw_unknown_doc(d)
    else:
        info = draw_cart(d, shape, body, label, textc, text)
    small = big.resize((32, 32), Image.LANCZOS)
    if info:
        (lx0, ly0, lx1, ly1), text, textc = info
        # text at native size, so its stems land on whole pixels
        width = lx1 - lx0 - 1
        for size in (13, 12, 11, 10, 9, 8, 7):
            font = ImageFont.truetype(FONT_BOLD if size >= 9 else FONT_SEMI, size)
            l, t, r, b = font.getbbox(text)
            if r - l <= width:
                break
        layer = Image.new("RGBA", (32, 32), (0, 0, 0, 0))
        ImageDraw.Draw(layer).text(((lx0 + lx1) / 2, (ly0 + ly1) / 2 + 0.5), text, font=font,
            fill=tuple(textc) + (255,), anchor="mm")
        small.alpha_composite(layer)
    return small


def to_tiles(img):
    """Quantises to 15 colours plus transparency and returns (gfx bytes, palette bgr555)."""
    alpha = img.getchannel("A")
    rgb = Image.new("RGB", img.size, (0, 0, 0))
    rgb.paste(img.convert("RGB"), mask=alpha.point(lambda a: 255 if a >= 112 else 0))
    q = rgb.quantize(colors=15, method=Image.MEDIANCUT, dither=Image.NONE)
    pal = q.getpalette()[:45]
    px = q.load()
    a = alpha.load()
    idx = [[0] * 32 for _ in range(32)]
    for y in range(32):
        for x in range(32):
            idx[y][x] = 0 if a[x, y] < 112 else px[x, y] + 1
    gfx = bytearray(512)
    for y in range(32):
        for x in range(0, 32, 2):
            ty, py, tx = y // 8, y % 8, x // 8
            off = (ty * 4 + tx) * 32 + py * 4 + (x % 8) // 2
            gfx[off] = idx[y][x] | (idx[y][x + 1] << 4)
    pltt = [0]
    for i in range(15):
        r, g, b = pal[i * 3:i * 3 + 3] if i * 3 + 2 < len(pal) else (0, 0, 0)
        pltt.append((r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10))
    # preview of what the DS will show
    prev = Image.new("RGBA", (32, 32), (0, 0, 0, 0))
    pp = prev.load()
    for y in range(32):
        for x in range(32):
            i = idx[y][x]
            if i:
                c = pltt[i]
                pp[x, y] = ((c & 31) << 3, ((c >> 5) & 31) << 3, ((c >> 10) & 31) << 3, 255)
    return gfx, pltt, prev


def main():
    out = []
    previews = []
    out.append("// Generated by tools/gen_system_icons.py. Do not edit.\n#pragma once\n\n")
    out.append("#define SYSTEM_ICON_COUNT %d\n" % len(SYSTEMS))
    gfx_all, pltt_all = [], []
    for e in SYSTEMS:
        g, p, prev = to_tiles(render(e))
        gfx_all.append(g)
        pltt_all.append(p)
        previews.append(prev)
    out.append("alignas(4) static const u8 sSystemIconGfx[SYSTEM_ICON_COUNT][512] = {\n")
    for g in gfx_all:
        out.append("  {" + ",".join(str(b) for b in g) + "},\n")
    out.append("};\n")
    out.append("alignas(4) static const u16 sSystemIconPltt[SYSTEM_ICON_COUNT][16] = {\n")
    for p in pltt_all:
        out.append("  {" + ",".join("0x%04X" % v for v in p) + "},\n")
    out.append("};\n")
    out.append("struct SystemIconExtension { const char* extension; u8 icon; };\n")
    out.append("static const SystemIconExtension sSystemIconExtensions[] = {\n")
    for i, e in enumerate(SYSTEMS):
        for ext in e[1]:
            out.append('  { "%s", %d },\n' % (ext, i))
    out.append("};\n")
    for i, e in enumerate(SYSTEMS):
        out.append("#define SYSTEM_ICON_%s %d\n" % (e[0].upper(), i))
    open("arm9/source/romBrowser/FileType/systemIcons.h", "w").write("".join(out))
    if len(sys.argv) > 1:
        sheet = Image.new("RGBA", (len(SYSTEMS) * 40 + 8, 48), (30, 30, 46, 255))
        for i, p in enumerate(previews):
            sheet.alpha_composite(p, (8 + i * 40, 8))
        sheet = sheet.resize((sheet.width * 3, sheet.height * 3), Image.NEAREST)
        sheet.save(sys.argv[1])


main()
