#include "common.h"
#include <string.h>
#include "gui/font/FallbackFont.h"
#include "NotoSansJP-Regular-10_nft2.h"
#include "NotoSansJP-Medium-7_5_nft2.h"
#include "ViewerGfx.h"

namespace vgfx
{
    // VRAM takes no 8 bit writes, so single pixels go in as halfwords
    static inline ITCM_CODE void put8(u8* p, u8 v)
    {
        vu16* h = (vu16*)((u32)p & ~1u);
        if ((u32)p & 1)
            *h = (*h & 0x00FF) | (v << 8);
        else
            *h = (*h & 0xFF00) | v;
    }

    static void fillRow(u8* p, int w, u8 index)
    {
        if (w <= 0)
            return;
        if ((u32)p & 1)
        {
            put8(p, index);
            p++;
            w--;
        }
        u16 pair = index | (index << 8);
        vu16* h = (vu16*)p;
        for (; w >= 2; w -= 2)
            *h++ = pair;
        if (w)
            put8((u8*)h, index);
    }
    const nft2_header_t* TextFont::sLatin = nullptr;
    const nft2_header_t* TextFont::sSmall = nullptr;
    const nft2_header_t* TextFont::sCjk = nullptr;

    // Direct-mapped cache from a character to its glyph, so a page does not walk the
    // CJK font's character map (about 300 runs) for every character it draws.
    struct GlyphCacheEntry
    {
        u16 character;
        u8 fontIdx;    // 0: none yet, 1: latin, 2: cjk, 3: missing
        u8 advance;
        const nft2_glyph_t* glyph;
    };
    static GlyphCacheEntry sGlyphCache[2048];

    u16 Mix(u16 a, u16 b, int t)
    {
        int ar = a & 31, ag = (a >> 5) & 31, ab = (a >> 10) & 31;
        int br = b & 31, bg = (b >> 5) & 31, bb = (b >> 10) & 31;
        int r = ar + (br - ar) * t / 16;
        int g = ag + (bg - ag) * t / 16;
        int bl = ab + (bb - ab) * t / 16;
        return r | (g << 5) | (bl << 10) | 0x8000;
    }

    static void ramp(vu16* palette, int base, u16 from, u16 to)
    {
        for (int i = 0; i < 16; i++)
            palette[base + i] = Mix(from, to, i + (i > 7 ? 1 : 0));
    }

    void BuildPalette(vu16* palette, const Colors& c)
    {
        palette[0] = c.background;
        for (int i = 1; i < 16; i++)
            palette[i] = c.background;
        ramp(palette, kRampText, c.background, c.text);
        ramp(palette, kRampDim, c.background, c.dim);
        ramp(palette, kRampAccent, c.background, c.accent);
        ramp(palette, kRampPanel, c.background, c.panel);
        ramp(palette, kRampPanelText, c.panel, c.text);
        ramp(palette, kRampPanelDim, c.panel, c.dim);
        ramp(palette, kRampPanelAccent, c.panel, c.accent);
        ramp(palette, kRampOnAccent, c.accent, c.onAccent);
        ramp(palette, kRampTrack, c.panel, c.track);
        // 4 levels of red and green, 6 of blue: thumbnails of pictures
        int idx = kCubeBase;
        for (int r = 0; r < 4; r++)
            for (int g = 0; g < 4; g++)
                for (int b = 0; b < 6; b++)
                    palette[idx++] = (r * 31 / 3) | ((g * 31 / 3) << 5) | ((b * 31 / 5) << 10) | 0x8000;
    }

    void Canvas8::Fill(u8 index) const
    {
        u32 v = index * 0x01010101u;
        for (int y = 0; y < height; y++)
        {
            u32* row = (u32*)(pixels + y * 256);
            for (int x = 0; x < width / 4; x++)
                row[x] = v;
        }
    }

    void Canvas8::FillRect(int x, int y, int w, int h, u8 index) const
    {
        if (x < 0) { w += x; x = 0; }
        if (y < 0) { h += y; y = 0; }
        if (x + w > width) w = width - x;
        if (y + h > height) h = height - y;
        if (w <= 0 || h <= 0)
            return;
        for (int yy = y; yy < y + h; yy++)
            fillRow(pixels + yy * 256 + x, w, index);
    }

    // coverage (0..15) of pixel (px, py) by a quarter circle of radius r centred at (cx, cy)
    static int cornerCoverage(int px, int py, int cx, int cy, int r)
    {
        int inside = 0;
        // 4x4 supersampling
        for (int sy = 0; sy < 4; sy++)
        {
            for (int sx = 0; sx < 4; sx++)
            {
                int dx = (px * 4 + sx * 1 + 0) * 2 + 1 - cx * 8;
                int dy = (py * 4 + sy * 1 + 0) * 2 + 1 - cy * 8;
                if (dx * dx + dy * dy <= r * r * 64)
                    inside++;
            }
        }
        return inside == 16 ? 15 : inside;
    }

    void Canvas8::RoundRect(int x, int y, int w, int h, int r, u8 rampBase) const
    {
        if (r * 2 > h) r = h / 2;
        if (r * 2 > w) r = w / 2;
        FillRect(x + r, y, w - 2 * r, h, rampBase + 15);
        FillRect(x, y + r, r, h - 2 * r, rampBase + 15);
        FillRect(x + w - r, y + r, r, h - 2 * r, rampBase + 15);
        for (int py = 0; py < r; py++)
        {
            for (int px = 0; px < r; px++)
            {
                int c = cornerCoverage(px, py, r, r, r);
                u8 v = rampBase + c;
                auto put = [&](int xx, int yy)
                {
                    if (xx >= 0 && yy >= 0 && xx < width && yy < height && c > 0)
                        put8(pixels + yy * 256 + xx, v);
                };
                put(x + px, y + py);
                put(x + w - 1 - px, y + py);
                put(x + px, y + h - 1 - py);
                put(x + w - 1 - px, y + h - 1 - py);
            }
        }
    }

    void Canvas8::Pill(int x, int y, int w, int h, u8 index, int r) const
    {
        if (r < 0 || r * 2 > h)
            r = h / 2;
        for (int yy = 0; yy < h; yy++)
        {
            int inset = 0;
            int dy = yy < r ? r - yy : (yy >= h - r ? yy - (h - r) + 1 : 0);
            if (dy > 0)
            {
                // half-pixel centres, so the ends look round
                int d2 = (2 * dy - 1) * (2 * dy - 1);
                int k = 0;
                while (k < r && (2 * (r - k) - 1) * (2 * (r - k) - 1) + d2 > 4 * r * r)
                    k++;
                inset = k;
            }
            FillRect(x + inset, y + yy, w - 2 * inset, 1, index);
        }
    }

    void TextFont::Init()
    {
        sLatin = (const nft2_header_t*)NotoSansJP_Regular_10_nft2;
        sSmall = (const nft2_header_t*)NotoSansJP_Medium_7_5_nft2;
        sCjk = nft2_getFallbackFont();
        memset(sGlyphCache, 0, sizeof(sGlyphCache));
    }

    static const GlyphCacheEntry& lookup(u16 c, const nft2_header_t* latin, const nft2_header_t* cjk)
    {
        GlyphCacheEntry& e = sGlyphCache[c & 2047];
        if (e.fontIdx != 0 && e.character == c)
            return e;
        e.character = c;
        int idx = c < 0x2E80 ? nft2_findGlyphIdxForCharacter(latin, c) : 0;
        if (idx != 0)
        {
            e.fontIdx = 1;
            e.glyph = &latin->glyphInfoPtr[idx];
        }
        else if (cjk && (idx = nft2_findGlyphIdxForCharacter(cjk, c)) != 0)
        {
            e.fontIdx = 2;
            e.glyph = &cjk->glyphInfoPtr[idx];
        }
        else if ((idx = nft2_findGlyphIdxForCharacter(latin, c)) != 0)
        {
            e.fontIdx = 1;
            e.glyph = &latin->glyphInfoPtr[idx];
        }
        else
        {
            e.fontIdx = 3;
            e.glyph = nullptr;
        }
        if (e.glyph)
        {
            int adv = e.glyph->spacingLeft + e.glyph->glyphWidth + e.glyph->spacingRight;
            e.advance = adv < 1 ? 1 : adv;
        }
        else
        {
            // a character no font has: a CJK one keeps its full width, so lines stay even
            e.advance = c >= 0x2E80 ? 12 : 6;
        }
        return e;
    }

    int TextFont::Advance(u16 c)
    {
        if (c == ' ')
            return 3;
        if (c == 0x3000) // ideographic space
            return 12;
        return lookup(c, sLatin, sCjk).advance;
    }

    static ITCM_CODE void drawGlyph(const Canvas8& canvas, const nft2_header_t* font, const nft2_glyph_t* glyph,
        int x, int y, u8 rampBase)
    {
        const u8* data = &font->glyphDataPtr[glyph->dataOffset];
        int gw = glyph->glyphWidth;
        int gh = glyph->glyphHeight;
        int rowBytes = (gw + 1) >> 1;
        for (int gy = 0; gy < gh; gy++, data += rowBytes)
        {
            int py = y + gy;
            if (py < 0 || py >= canvas.height)
                continue;
            u8* row = canvas.pixels + py * 256;
            for (int gx = 0; gx < gw; gx++)
            {
                u32 v = data[gx >> 1];
                v = (gx & 1) ? (v >> 4) : (v & 0xF);
                if (v == 0)
                    continue;
                int px = x + gx;
                if (px < 0 || px >= canvas.width)
                    continue;
                put8(row + px, rampBase + v);
            }
        }
    }

    int TextFont::DrawChar(const Canvas8& canvas, int x, int y, u16 c, u8 rampBase)
    {
        if (c == ' ')
            return 3;
        if (c == 0x3000)
            return 12;
        const GlyphCacheEntry& e = lookup(c, sLatin, sCjk);
        if (!e.glyph)
            return e.advance;
        const nft2_header_t* font = e.fontIdx == 2 ? sCjk : sLatin;
        int top = y + Ascent() - font->ascend + e.glyph->spacingTop;
        drawGlyph(canvas, font, e.glyph, x + e.glyph->spacingLeft, top, rampBase);
        return e.advance;
    }

    int TextFont::Measure(const char16_t* text)
    {
        int w = 0;
        while (*text)
            w += Advance(*text++);
        return w;
    }

    int TextFont::DrawString(const Canvas8& canvas, int x, int y, const char16_t* text, u8 rampBase, int maxWidth)
    {
        int start = x;
        int ellipsis = Advance(0x2026);
        bool cut = maxWidth > 0 && Measure(text) > maxWidth;
        while (*text)
        {
            int adv = Advance(*text);
            if (cut && x - start + adv > maxWidth - ellipsis)
            {
                x += DrawChar(canvas, x, y, 0x2026, rampBase);
                break;
            }
            x += DrawChar(canvas, x, y, *text, rampBase);
            text++;
        }
        return x - start;
    }

    u32 NextUtf8(const char*& p)
    {
        u8 c = *p;
        if (c == 0)
            return 0;
        p++;
        if (c < 0x80)
            return c;
        int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        u32 cp = c & (0x3F >> extra);
        for (int i = 0; i < extra && (*p & 0xC0) == 0x80; i++)
            cp = (cp << 6) | (*p++ & 0x3F);
        return cp;
    }

    static void utf8To16(const char* text, char16_t* out, int max)
    {
        int n = 0;
        u32 c;
        while (n < max - 1 && (c = NextUtf8(text)) != 0)
            out[n++] = c < 0x10000 ? (char16_t)c : u'?';
        out[n] = 0;
    }

    int TextFont::DrawUtf8(const Canvas8& canvas, int x, int y, const char* text, u8 rampBase, int maxWidth)
    {
        char16_t buf[128];
        utf8To16(text, buf, 128);
        return DrawString(canvas, x, y, buf, rampBase, maxWidth);
    }

    int TextFont::MeasureUtf8(const char* text)
    {
        char16_t buf[128];
        utf8To16(text, buf, 128);
        return Measure(buf);
    }

    int TextFont::DrawSmall(const Canvas8& canvas, int x, int y, const char* text, u8 rampBase)
    {
        int start = x;
        while (*text)
        {
            u16 c = (u8)*text++;
            int idx = nft2_findGlyphIdxForCharacter(sSmall, c);
            const nft2_glyph_t* g = &sSmall->glyphInfoPtr[idx];
            if (c != ' ')
                drawGlyph(canvas, sSmall, g, x + g->spacingLeft, y + g->spacingTop, rampBase);
            x += c == ' ' ? 3 : g->spacingLeft + g->glyphWidth + g->spacingRight;
        }
        return x - start;
    }

    int TextFont::MeasureSmall(const char* text)
    {
        int w = 0;
        while (*text)
        {
            u16 c = (u8)*text++;
            int idx = nft2_findGlyphIdxForCharacter(sSmall, c);
            const nft2_glyph_t* g = &sSmall->glyphInfoPtr[idx];
            w += c == ' ' ? 3 : g->spacingLeft + g->glyphWidth + g->spacingRight;
        }
        return w;
    }
}
