#!/usr/bin/env python3
"""Draws the GBA slot page's icons and clock digits as 4 bit alpha masks.

Writes arm9/source/gbaSlot/ui/UiAssets.inc. Every icon is drawn as vector
shapes at 8x and scaled down, so the edges come out antialiased. The clock
digits come from Inter (SIL Open Font License), if it is installed.

    python3 tools/make_ui_assets.py
"""
import math, os, sys
from PIL import Image, ImageDraw, ImageFont

SS = 8  # supersampling

def canvas(size):
    img = Image.new("L", (size * SS, size * SS), 0)
    return img, ImageDraw.Draw(img)

class P:
    """Pen in icon units: the icon is 24 units across, whatever its pixel size."""
    def __init__(self, d, size):
        self.d = d
        self.k = size * SS / 24.0
    def s(self, v):
        return v * self.k
    def pt(self, x, y):
        return (x * self.k, y * self.k)
    def line(self, pts, w=2.0, round_caps=True):
        p = [self.pt(*q) for q in pts]
        self.d.line(p, fill=255, width=max(1, int(round(self.s(w)))), joint="curve")
        if round_caps:
            r = self.s(w) / 2
            for (x, y) in (p[0], p[-1]):
                self.d.ellipse([x - r, y - r, x + r, y + r], fill=255)
    def poly(self, pts, fill=255):
        self.d.polygon([self.pt(*q) for q in pts], fill=fill)
    def rect(self, x0, y0, x1, y1, r=0.0, fill=255):
        self.d.rounded_rectangle([self.s(x0), self.s(y0), self.s(x1), self.s(y1)], radius=self.s(r), fill=fill)
    def rect_outline(self, x0, y0, x1, y1, r=0.0, w=2.0):
        self.rect(x0, y0, x1, y1, r)
        self.rect(x0 + w, y0 + w, x1 - w, y1 - w, max(0.0, r - w), fill=0)
    def circle(self, cx, cy, r, fill=255):
        self.d.ellipse([self.s(cx - r), self.s(cy - r), self.s(cx + r), self.s(cy + r)], fill=fill)
    def ring(self, cx, cy, r, w=2.0):
        self.circle(cx, cy, r)
        self.circle(cx, cy, r - w, fill=0)
    def arc(self, cx, cy, r, a0, a1, w=2.0):
        box = [self.s(cx - r), self.s(cy - r), self.s(cx + r), self.s(cy + r)]
        self.d.arc(box, a0, a1, fill=255, width=int(round(self.s(w))))
        for a in (a0, a1):
            x = cx + (r - w / 2) * math.cos(math.radians(a))
            y = cy + (r - w / 2) * math.sin(math.radians(a))
            self.circle(x, y, w / 2)

def icon_game(p):
    p.rect(1.5, 6, 22.5, 18.5, 6)
    p.rect(5, 11, 11, 13.2, 0.6, fill=0)
    p.rect(6.9, 9.1, 9.1, 15.1, 0.6, fill=0)
    p.circle(16, 10.8, 1.5, fill=0)
    p.circle(18.6, 13.6, 1.5, fill=0)

def icon_folder(p):
    p.poly([(2, 5), (9, 5), (11, 7.5), (22, 7.5), (22, 19.5), (2, 19.5)])
    p.rect(2, 7.5, 22, 19.5, 1.5)
    p.rect(2, 4.5, 10, 9, 1.5)

def icon_sliders(p):
    for y, kx in ((6, 15), (12, 8), (18, 13)):
        p.line([(3, y), (21, y)], 2)
        p.circle(kx, y, 3.1)
        p.circle(kx, y, 1.3, fill=0)

def icon_gear(p):
    cx, cy = 12, 12
    pts = []
    teeth = 8
    for i in range(teeth * 4):
        a = math.radians(i * 360 / (teeth * 4) - 6)
        r = 10.5 if (i % 4) in (0, 1) else 7.8
        pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    p.poly(pts)
    p.circle(cx, cy, 8.3)
    p.circle(cx, cy, 3.4, fill=0)

def icon_power(p):
    p.arc(12, 13, 8.5, -55, 235, 2.4)
    p.line([(12, 2.5), (12, 11)], 2.4)

def icon_play(p):
    p.poly([(7, 4), (20, 12), (7, 20)])

def icon_star(p):
    pts = []
    for i in range(10):
        a = math.radians(-90 + i * 36)
        r = 10.5 if i % 2 == 0 else 4.4
        pts.append((12 + r * math.cos(a), 12.8 + r * math.sin(a)))
    p.poly(pts)

def icon_clock(p):
    p.ring(12, 12, 10, 2.2)
    p.line([(12, 6.5), (12, 12), (16, 14.5)], 2.2)

def icon_list(p):
    for y in (6, 12, 18):
        p.circle(4.5, y, 1.8)
        p.line([(9, y), (21, y)], 2.2)

def icon_usb(p):
    p.line([(12, 4), (12, 21)], 2)
    p.poly([(12, 1.5), (15, 6), (9, 6)])
    p.line([(12, 15), (6.5, 11.5), (6.5, 9)], 2)
    p.circle(6.5, 8, 2.2)
    p.line([(12, 17), (17.5, 13.5), (17.5, 10.5)], 2)
    p.rect(15.5, 7.5, 19.5, 11, 0.4)
    p.circle(12, 20.5, 2.4)

def icon_chip(p):
    p.rect(5, 5, 19, 19, 2)
    p.rect(8.5, 8.5, 15.5, 15.5, 1, fill=0)
    for v in (8.5, 12, 15.5):
        p.line([(v, 1.5), (v, 5)], 1.6, False)
        p.line([(v, 19), (v, 22.5)], 1.6, False)
        p.line([(1.5, v), (5, v)], 1.6, False)
        p.line([(19, v), (22.5, v)], 1.6, False)

def icon_search(p):
    p.ring(10, 10, 7.2, 2.4)
    p.line([(15.2, 15.2), (21, 21)], 3)

def icon_upload(p):
    p.line([(12, 15), (12, 3.5)], 2.4)
    p.line([(7, 8.5), (12, 3.5), (17, 8.5)], 2.4)
    p.line([(3.5, 14), (3.5, 20), (20.5, 20), (20.5, 14)], 2.4)

def icon_download(p):
    p.line([(12, 3.5), (12, 14.5)], 2.4)
    p.line([(7, 9.5), (12, 14.5), (17, 9.5)], 2.4)
    p.line([(3.5, 14), (3.5, 20), (20.5, 20), (20.5, 14)], 2.4)

def icon_copy(p):
    p.rect_outline(8, 7.5, 20.5, 21, 2, 2.2)
    p.line([(4, 15.5), (4, 5), (5.5, 3.5), (14.5, 3.5)], 2.2)

def icon_trash(p):
    p.line([(3.5, 6), (20.5, 6)], 2.2)
    p.line([(9, 6), (9.5, 3), (14.5, 3), (15, 6)], 2)
    p.poly([(5.5, 7.5), (18.5, 7.5), (17.2, 21), (6.8, 21)])
    p.line([(10, 10.5), (10.3, 18)], 1.6)
    p.line([(14, 10.5), (13.7, 18)], 1.6)
    # cut the slots
    p.d.line([p.pt(10, 10.5), p.pt(10.3, 18)], fill=0, width=int(p.s(1.6)))
    p.d.line([p.pt(14, 10.5), p.pt(13.7, 18)], fill=0, width=int(p.s(1.6)))

def icon_pencil(p):
    p.poly([(15.5, 3.5), (20.5, 8.5), (9, 20), (4, 20), (4, 15)])
    p.d.line([p.pt(13.2, 5.8), p.pt(18.2, 10.8)], fill=0, width=int(p.s(1.4)))

def icon_folder_plus(p):
    icon_folder(p)
    p.d.line([p.pt(12, 10.5), p.pt(12, 17)], fill=0, width=int(p.s(2)))
    p.d.line([p.pt(8.8, 13.7), p.pt(15.2, 13.7)], fill=0, width=int(p.s(2)))

def icon_check(p):
    p.line([(4.5, 12.5), (9.8, 17.8), (19.8, 6.5)], 3)

def icon_back(p):
    p.line([(15, 4), (7, 12), (15, 20)], 3)

def icon_next(p):
    p.line([(9, 4), (17, 12), (9, 20)], 3)

def icon_sd(p):
    p.poly([(5, 2.5), (15, 2.5), (19.5, 7), (19.5, 21.5), (5, 21.5)])
    for x in (8, 11, 14):
        p.rect(x - 0.8, 4.5, x + 0.8, 8.5, 0.3, fill=0)

def icon_cart(p):
    p.poly([(3, 3), (21, 3), (21, 21), (3, 21)])
    p.rect(6, 6, 18, 14, 1, fill=0)
    p.rect(8, 8, 16, 12, 0.5)
    for x in (6, 9, 12, 15, 18):
        p.rect(x - 0.6, 17, x + 0.6, 21, 0, fill=0)

def icon_screens(p):
    p.rect_outline(5, 1.5, 19, 10.5, 1.2, 1.8)
    p.rect_outline(3, 12.5, 21, 22.5, 1.5, 1.8)
    p.rect(6, 15.5, 18, 19.5, 0.5)

def icon_sun(p):
    p.circle(12, 12, 4.6)
    for i in range(8):
        a = math.radians(i * 45)
        p.line([(12 + 7.3 * math.cos(a), 12 + 7.3 * math.sin(a)),
                (12 + 10.2 * math.cos(a), 12 + 10.2 * math.sin(a))], 2)

def icon_frame(p):
    p.rect_outline(2, 3.5, 22, 20.5, 2, 2.2)
    p.rect(6.5, 8, 17.5, 16, 0.8)

def icon_info(p):
    p.circle(12, 12, 10.5)
    p.circle(12, 7.2, 1.6, fill=0)
    p.rect(10.6, 10, 13.4, 17.8, 0.6, fill=0)

def icon_save(p):
    p.poly([(3, 3), (17.5, 3), (21, 6.5), (21, 21), (3, 21)])
    p.rect(7, 3, 16, 9, 0.6, fill=0)
    p.rect(12.5, 4.3, 14.6, 7.8, 0.3)
    p.rect(6.5, 13, 17.5, 21, 1, fill=0)

def icon_warning(p):
    p.poly([(12, 2), (22.5, 20.5), (1.5, 20.5)])
    p.rect(10.8, 8, 13.2, 14.5, 0.6, fill=0)
    p.circle(12, 17.3, 1.4, fill=0)

def icon_file(p):
    p.poly([(5, 2), (14.5, 2), (19.5, 7), (19.5, 22), (5, 22)])
    p.poly([(14, 2), (14, 7.5), (19.5, 7.5)], fill=0)
    p.d.line([p.pt(8.5, 12.5), p.pt(16, 12.5)], fill=0, width=int(p.s(1.6)))
    p.d.line([p.pt(8.5, 16.5), p.pt(16, 16.5)], fill=0, width=int(p.s(1.6)))

def icon_image(p):
    p.rect_outline(2, 4, 22, 20, 2, 2)
    p.poly([(4.5, 17.5), (9.5, 11), (13, 15), (15.5, 12.5), (19.5, 17.5)])
    p.circle(16.5, 8.5, 1.8)

def icon_book(p):
    p.poly([(12, 5.5), (20.5, 3.5), (20.5, 18.5), (12, 20.5)])
    p.poly([(12, 5.5), (3.5, 3.5), (3.5, 18.5), (12, 20.5)])
    p.d.line([p.pt(12, 5.5), p.pt(12, 20.5)], fill=0, width=int(p.s(1.3)))

def icon_home(p):
    p.poly([(12, 2.5), (22, 11), (19.5, 11), (19.5, 21), (4.5, 21), (4.5, 11), (2, 11)])
    p.rect(10, 14, 14, 21, 0.5, fill=0)

def icon_restore(p):
    p.arc(12, 12, 9, 200, 520 - 30, 2.4)
    p.poly([(1.2, 9.5), (7.8, 9.5), (3.2, 15.3)])

def icon_close(p):
    p.line([(5.5, 5.5), (18.5, 18.5)], 2.6)
    p.line([(18.5, 5.5), (5.5, 18.5)], 2.6)

def icon_select_all(p):
    p.rect_outline(2.5, 2.5, 21.5, 21.5, 3, 2)
    p.line([(7, 12.5), (10.5, 16), (17, 8.5)], 2.4)

ICONS = [
    ("GAME", icon_game), ("FOLDER", icon_folder), ("SLIDERS", icon_sliders), ("GEAR", icon_gear),
    ("POWER", icon_power), ("PLAY", icon_play), ("STAR", icon_star), ("CLOCK", icon_clock),
    ("LIST", icon_list), ("USB", icon_usb), ("CHIP", icon_chip), ("SEARCH", icon_search),
    ("UPLOAD", icon_upload), ("DOWNLOAD", icon_download), ("COPY", icon_copy), ("TRASH", icon_trash),
    ("PENCIL", icon_pencil), ("FOLDER_PLUS", icon_folder_plus), ("CHECK", icon_check), ("BACK", icon_back),
    ("NEXT", icon_next), ("SD", icon_sd), ("CART", icon_cart), ("SCREENS", icon_screens),
    ("SUN", icon_sun), ("FRAME", icon_frame), ("INFO", icon_info), ("SAVE", icon_save),
    ("WARNING", icon_warning), ("FILE", icon_file), ("IMAGE", icon_image), ("BOOK", icon_book),
    ("HOME", icon_home), ("RESTORE", icon_restore), ("CLOSE", icon_close), ("SELECT_ALL", icon_select_all),
]
SIZES = (12, 16, 24)

def render_icon(fn, size):
    img, d = canvas(size)
    fn(P(d, size))
    return img.resize((size, size), Image.LANCZOS)

def pack4(img):
    w, h = img.size
    px = img.load()
    out = []
    for y in range(h):
        row = []
        for x in range(0, w, 2):
            a = min(15, (px[x, y] + 8) // 17)
            b = min(15, (px[x + 1, y] + 8) // 17) if x + 1 < w else 0
            row.append(a | (b << 4))
        out += row
    return out

def find_font(names):
    for n in names:
        for root in ("/usr/share/fonts",):
            for dp, _, fs in os.walk(root):
                if n in fs:
                    return os.path.join(dp, n)
    return None

def render_digits(path, px_size):
    font = ImageFont.truetype(path, px_size * SS)
    chars = "0123456789:/"
    glyphs = []
    asc, desc = font.getmetrics()
    height = int(math.ceil((asc * 0.78) / SS)) + 2  # digit height: cap height of Inter is ~0.73 em
    for c in chars:
        bbox = font.getbbox(c)
        adv = font.getlength(c)
        if c in "0123456789":
            adv = max(font.getlength(str(i)) for i in range(10))  # tabular
        w = int(math.ceil(adv / SS)) + 1
        img = Image.new("L", (w * SS, (height + 2) * SS), 0)
        d = ImageDraw.Draw(img)
        # baseline at the bottom of the box
        x = (w * SS - font.getlength(c)) / 2
        top = asc - int(height * SS)
        d.text((x, -top), c, fill=255, font=font)
        img = img.resize((w, height + 2), Image.LANCZOS)
        glyphs.append((c, img))
    return glyphs

def main():
    here = os.path.dirname(os.path.abspath(__file__))
    out_path = os.path.join(here, "..", "arm9", "source", "gbaSlot", "ui", "UiAssets.inc")
    lines = ["// Generated by tools/make_ui_assets.py, don't edit.",
             "// 4 bit alpha masks, two pixels a byte (low nibble first), rows padded to a byte.", ""]
    names = []
    for size in SIZES:
        for name, fn in ICONS:
            img = render_icon(fn, size)
            data = pack4(img)
            sym = f"kIcon{size}_{name}"
            lines.append(f"static const u8 {sym}[{len(data)}] = {{")
            for i in range(0, len(data), 24):
                lines.append("    " + ", ".join(str(v) for v in data[i:i + 24]) + ",")
            lines.append("};")
    lines.append("")
    # the order of enum class UiIcon in Ui.h
    lines.append("// order: " + ", ".join(name.title().replace('_', '') for name, _ in ICONS))
    lines.append("static_assert((int)UiIcon::Count == %d, \"UiIcon and the icons differ\");" % len(ICONS))
    lines.append("")
    for size in SIZES:
        lines.append(f"static const u8* const kIcons{size}[] = {{")
        for name, _ in ICONS:
            lines.append(f"    kIcon{size}_{name},")
        lines.append("};")
    lines.append("")

    font = find_font(["Inter-SemiBold.otf", "InterDisplay-SemiBold.otf", "DejaVuSans-Bold.ttf"])
    for label, px in (("Big", 40), ("Mid", 22)):
        glyphs = render_digits(font, px)
        h = glyphs[0][1].size[1]
        lines.append(f"// {os.path.basename(font)}, {px} px")
        lines.append(f"#define UI_DIGITS_{label.upper()}_HEIGHT {h}")
        for c, img in glyphs:
            data = pack4(img)
            sym = f"kDigit{label}_{'colon' if c == ':' else 'slash' if c == '/' else c}"
            lines.append(f"static const u8 {sym}[{len(data)}] = {{")
            for i in range(0, len(data), 24):
                lines.append("    " + ", ".join(str(v) for v in data[i:i + 24]) + ",")
            lines.append("};")
        lines.append(f"static const UiDigit kDigits{label}[12] = {{")
        for c, img in glyphs:
            sym = f"kDigit{label}_{'colon' if c == ':' else 'slash' if c == '/' else c}"
            lines.append(f"    {{ {img.size[0]}, {sym} }}, // '{c}'")
        lines.append("};")
        lines.append("")

    with open(out_path, "w") as f:
        f.write("\n".join(lines) + "\n")
    # a contact sheet, to look at
    if len(sys.argv) > 1:
        sheet = Image.new("L", (len(ICONS) * 28, 70), 0)
        for i, (name, fn) in enumerate(ICONS):
            sheet.paste(render_icon(fn, 24), (i * 28 + 2, 2))
            sheet.paste(render_icon(fn, 16), (i * 28 + 6, 30))
            sheet.paste(render_icon(fn, 12), (i * 28 + 8, 52))
        sheet = sheet.resize((sheet.size[0] * 3, sheet.size[1] * 3), Image.NEAREST)
        sheet.save(sys.argv[1])

main()
