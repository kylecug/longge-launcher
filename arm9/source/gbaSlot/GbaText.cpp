#include "common.h"
#include <string.h>
#include "GbaText.h"

#define LINE_BUFFER_HEIGHT  24

static u8 sLineBuffer[256 * LINE_BUFFER_HEIGHT];

int gbaText_utf8ToUtf16(const char* src, char16_t* dst, int dstLength)
{
    int count = 0;
    const u8* s = (const u8*)src;
    while (*s && count < dstLength - 1)
    {
        u32 c = *s++;
        if (c >= 0xF0)
        {
            // outside the BMP: no font has it, skip the sequence
            for (int i = 0; i < 3 && (*s & 0xC0) == 0x80; i++)
                s++;
            c = '?';
        }
        else if (c >= 0xE0)
        {
            c = (c & 0x0F) << 12;
            if ((*s & 0xC0) == 0x80) c |= (*s++ & 0x3F) << 6;
            if ((*s & 0xC0) == 0x80) c |= (*s++ & 0x3F);
        }
        else if (c >= 0xC0)
        {
            c = (c & 0x1F) << 6;
            if ((*s & 0xC0) == 0x80) c |= (*s++ & 0x3F);
        }
        else if (c >= 0x80)
        {
            c = '?';
        }
        dst[count++] = (char16_t)c;
    }
    dst[count] = 0;
    return count;
}

bool gbaText_canRender(const nft2_header_t* font, const char* utf8)
{
    // (the whole page's Chinese is checked at once: several hundred characters)
    static char16_t text[1024];
    gbaText_utf8ToUtf16(utf8, text, 1024);
    const nft2_header_t* fallback = nft2_getFallbackFont();
    for (int i = 0; text[i]; i++)
    {
        if (text[i] <= ' ')
            continue;
        if (nft2_findGlyphIdxForCharacter(font, text[i]) != 0)
            continue;
        if (fallback && nft2_findGlyphIdxForCharacter(fallback, text[i]) != 0)
            continue;
        return false;
    }
    return true;
}

int gbaText_measure(const nft2_header_t* font, const char* utf8)
{
    char16_t text[128];
    gbaText_utf8ToUtf16(utf8, text, 128);
    u32 width = 0, height = 0;
    nft2_measureString(font, text, width, height);
    return (int)width;
}

u16 gbaMix(u16 a, u16 b, int amount)
{
    int r = (a & 31) + ((((b & 31) - (a & 31)) * amount) >> 8);
    int g = ((a >> 5) & 31) + (((((b >> 5) & 31) - ((a >> 5) & 31)) * amount) >> 8);
    int bl = ((a >> 10) & 31) + (((((b >> 10) & 31) - ((a >> 10) & 31)) * amount) >> 8);
    return Rgb15(r, g, bl);
}

void gbaFill(vu16* fb, int x, int y, int w, int h, u16 color)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > 256) w = 256 - x;
    for (int row = 0; row < h; row++)
    {
        vu16* line = fb + (y + row) * 256 + x;
        for (int col = 0; col < w; col++)
            line[col] = color;
    }
}

void gbaText_draw(vu16* fb, int fbHeight, int x, int y, int maxWidth, const char* utf8,
    u16 color, const nft2_header_t* font, GbaTextAlign align)
{
    char16_t text[128];
    gbaText_utf8ToUtf16(utf8, text, 128);
    if (maxWidth > 256)
        maxWidth = 256;
    if (maxWidth <= 0)
        return;

    memset(sLineBuffer, 0, sizeof(sLineBuffer));
    nft2_string_render_params_t params;
    params.x = 0;
    params.y = 0;
    params.width = maxWidth;
    params.height = LINE_BUFFER_HEIGHT;
    params.textWidth = 0;
    params.a5i3 = true;
    params.onlyRenderWholeGlyphs = true;
    nft2_renderString(font, text, sLineBuffer, 256, &params);

    int width = (int)params.textWidth;
    if (width > maxWidth)
        width = maxWidth;
    int left = x;
    if (align == GbaTextAlign::Center)
        left = x - width / 2;
    else if (align == GbaTextAlign::Right)
        left = x - width;

    for (int row = 0; row < LINE_BUFFER_HEIGHT; row++)
    {
        int fy = y + row;
        if (fy < 0 || fy >= fbHeight)
            continue;
        const u8* src = &sLineBuffer[row * 256];
        vu16* line = fb + fy * 256;
        for (int col = 0; col < maxWidth; col++)
        {
            u32 value = src[col];
            if (value == 0)
                continue;
            int fx = left + col;
            if (fx < 0 || fx >= 256)
                continue;
            // a5i3: the glyph's 4 bit coverage sits in the top nibble
            int alpha = value >> 4;
            line[fx] = alpha >= 15 ? color : gbaMix(line[fx], color, alpha * 256 / 15);
        }
    }
}
