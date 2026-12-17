#include "common.h"
#include <string.h>
#include "ClassicText.h"

namespace classic
{
    namespace
    {
        struct Glyph
        {
            const nft2_header_t* font;
            const nft2_glyph_t* glyph;
            int yAdjust;
        };

        // the font's glyph, else the fallback font's (CJK), else the font's default one
        Glyph Resolve(const nft2_header_t* font, u16 c)
        {
            int idx = nft2_findGlyphIdxForCharacter(font, c);
            if (idx == 0)
            {
                const nft2_header_t* fallback = nft2_getFallbackFont();
                if (fallback)
                {
                    int fallbackIdx = nft2_findGlyphIdxForCharacter(fallback, c);
                    if (fallbackIdx != 0)
                    {
                        int adjust = (int)font->ascend - (int)fallback->ascend;
                        return { fallback, &fallback->glyphInfoPtr[fallbackIdx], adjust > 0 ? adjust : 0 };
                    }
                }
            }
            return { font, &font->glyphInfoPtr[idx], 0 };
        }

        int Advance(const nft2_header_t* font, u16 c)
        {
            Glyph g = Resolve(font, c);
            return g.glyph->spacingLeft + g.glyph->glyphWidth + g.glyph->spacingRight;
        }

        const char16_t kDots[] = u"...";
    }

    void Coverage::Clear() const
    {
        memset(pixels, 0, width * height);
    }

    void Utf8To16(const char* text, char16_t* out, int max)
    {
        int n = 0;
        const u8* p = (const u8*)text;
        while (*p && n < max - 1)
        {
            u32 c = *p++;
            int extra = 0;
            if (c >= 0xF0) { c &= 0x07; extra = 3; }
            else if (c >= 0xE0) { c &= 0x0F; extra = 2; }
            else if (c >= 0xC0) { c &= 0x1F; extra = 1; }
            for (int i = 0; i < extra && (*p & 0xC0) == 0x80; i++)
                c = (c << 6) | (*p++ & 0x3F);
            out[n++] = c < 0x10000 ? (char16_t)c : u'?';
        }
        out[n] = 0;
    }

    int Measure(const nft2_header_t* font, const char16_t* text)
    {
        int w = 0;
        while (*text)
            w += Advance(font, *text++);
        return w;
    }

    int Measure(const nft2_header_t* font, const char* text)
    {
        char16_t buffer[128];
        Utf8To16(text, buffer, 128);
        return Measure(font, buffer);
    }

    int LineHeight(const nft2_header_t* font)
    {
        return font->ascend + font->descend;
    }

    int Draw(const Coverage& canvas, const nft2_header_t* font, const char16_t* text, int x, int y,
        int clipLeft, int clipRight)
    {
        if (clipLeft < 0)
            clipLeft = 0;
        if (clipRight > canvas.width)
            clipRight = canvas.width;
        while (*text)
        {
            Glyph g = Resolve(font, *text++);
            const nft2_glyph_t* glyph = g.glyph;
            x += glyph->spacingLeft;
            const int gw = glyph->glyphWidth;
            const int gh = glyph->glyphHeight;
            const int rowBytes = (gw + 1) >> 1;
            const u8* data = &g.font->glyphDataPtr[glyph->dataOffset];
            const int top = y + glyph->spacingTop + g.yAdjust;
            if (x + gw > clipLeft && x < clipRight)
            {
                for (int gy = 0; gy < gh; gy++, data += rowBytes)
                {
                    int py = top + gy;
                    if (py < 0 || py >= canvas.height)
                        continue;
                    u8* row = canvas.pixels + py * canvas.width;
                    for (int gx = 0; gx < gw; gx++)
                    {
                        int px = x + gx;
                        if (px < clipLeft || px >= clipRight)
                            continue;
                        u32 v = data[gx >> 1];
                        v = (gx & 1) ? (v >> 4) : (v & 0xF);
                        if (v > row[px])
                            row[px] = v;
                    }
                }
            }
            x += gw + glyph->spacingRight;
        }
        return x;
    }

    int DrawFit(const Coverage& canvas, const nft2_header_t* font, const char16_t* text, int x, int y, int maxWidth)
    {
        int width = Measure(font, text);
        if (width <= maxWidth)
        {
            Draw(canvas, font, text, x, y);
            return width;
        }
        // as many characters as fit before the dots
        const int dots = Measure(font, kDots);
        char16_t cut[128];
        int n = 0;
        int used = 0;
        while (text[n] && n < 127)
        {
            int adv = Advance(font, text[n]);
            if (used + adv > maxWidth - dots)
                break;
            used += adv;
            cut[n] = text[n];
            n++;
        }
        cut[n] = 0;
        int end = Draw(canvas, font, cut, x, y);
        Draw(canvas, font, kDots, end, y);
        return used + dots;
    }

    int DrawFitEnd(const Coverage& canvas, const nft2_header_t* font, const char16_t* text, int x, int y, int maxWidth)
    {
        int width = Measure(font, text);
        if (width <= maxWidth)
        {
            Draw(canvas, font, text, x, y);
            return width;
        }
        const int dots = Measure(font, kDots);
        int length = 0;
        while (text[length])
            length++;
        int start = length;
        int used = 0;
        while (start > 0)
        {
            int adv = Advance(font, text[start - 1]);
            if (used + adv > maxWidth - dots)
                break;
            used += adv;
            start--;
        }
        int end = Draw(canvas, font, kDots, x, y);
        Draw(canvas, font, text + start, end, y);
        return used + dots;
    }
}
