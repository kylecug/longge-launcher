#include "common.h"
#include <string.h>
#include "fat/File.h"
#include "GbaText.h"
#include "GbaBorder.h"

static inline u16 dither15(int r, int g, int b, bool odd)
{
    if (odd)
    {
        r += 4; g += 4; b += 4;
    }
    if (r > 255) r = 255;
    if (g > 255) g = 255;
    if (b > 255) b = 255;
    return Rgb15(r >> 3, g >> 3, b >> 3);
}

static void drawGradient(vu16* dst, int frame, const GbaBorderInfo& info)
{
    // from a dim shade of the favourite colour at the top to near black at the bottom
    for (int y = 0; y < 192; y++)
    {
        int topWeight = 192 - y;
        int r = 10 + (info.accentR * 70 / 255) * topWeight / 192;
        int g = 10 + (info.accentG * 70 / 255) * topWeight / 192;
        int b = 16 + (info.accentB * 70 / 255) * topWeight / 192;
        vu16* line = dst + y * 256;
        for (int x = 0; x < 256; x++)
            line[x] = dither15(r, g, b, ((x + y + frame) & 1) != 0);
    }
}

static void drawFrame(vu16* dst, const GbaBorderInfo& info)
{
    u16 accent = Rgb15(info.accentR >> 3, info.accentG >> 3, info.accentB >> 3);
    u16 shadow = Rgb15(0, 0, 1);
    int x0 = GBA_PICTURE_X - 1, y0 = GBA_PICTURE_Y - 1;
    int x1 = GBA_PICTURE_X + GBA_PICTURE_W, y1 = GBA_PICTURE_Y + GBA_PICTURE_H;
    // a soft shadow under the picture, then a thin line in the favourite colour
    gbaFill(dst, x0 + 2, y1 + 1, x1 - x0, 1, gbaMix(dst[(y1 + 1) * 256 + x0 + 2], shadow, 160));
    gbaFill(dst, x1 + 1, y0 + 2, 1, y1 - y0, gbaMix(dst[(y0 + 2) * 256 + x1 + 1], shadow, 160));
    gbaFill(dst, x0, y0, x1 - x0 + 1, 1, accent);
    gbaFill(dst, x0, y1, x1 - x0 + 1, 1, accent);
    gbaFill(dst, x0, y0, 1, y1 - y0 + 1, accent);
    gbaFill(dst, x1, y0, 1, y1 - y0 + 1, accent);
}

static void drawConfetti(vu16* dst)
{
    static const u16 colors[] =
    {
        Rgb15(31, 12, 12), Rgb15(31, 26, 6), Rgb15(10, 28, 12),
        Rgb15(10, 20, 31), Rgb15(26, 12, 31), Rgb15(31, 18, 26)
    };
    u32 seed = 0x1234;
    for (int i = 0; i < 110; i++)
    {
        seed = seed * 1103515245 + 12345;
        int x = (seed >> 8) % 252;
        seed = seed * 1103515245 + 12345;
        int band = (seed >> 8) & 1;
        int y = band ? 2 + ((seed >> 12) % 11) : 179 + ((seed >> 12) % 10);
        // keep clear of the texts: date and name sit at the top ends,
        // the wish in the middle of the bottom
        if (band && (x < 100 || x > 196))
            continue;
        if (!band && x > 60 && x < 196)
            continue;
        gbaFill(dst, x, y, (i & 1) ? 3 : 2, (i & 2) ? 2 : 3, colors[i % 6]);
    }
}

static void drawShadowedText(vu16* dst, int x, int y, int maxWidth, const char* text,
    u16 color, const nft2_header_t* font, GbaTextAlign align)
{
    if (!text || !text[0])
        return;
    gbaText_draw(dst, 192, x + 1, y + 1, maxWidth, text, Rgb15(0, 0, 2), font, align);
    gbaText_draw(dst, 192, x, y, maxWidth, text, color, font, align);
}

void gbaBorder_render(vu16* dst, int frame, const GbaBorderInfo& info, const u16* background)
{
    if (background)
    {
        for (int i = 0; i < 256 * 192; i++)
            dst[i] = background[i];
    }
    else
    {
        drawGradient(dst, frame, info);
    }
    drawFrame(dst, info);
    // confetti goes under the texts so it never covers a letter
    if (info.showInfo && info.font && info.confetti)
        drawConfetti(dst);

    if (!info.showInfo || !info.font)
        return;

    u16 text = Rgb15(29, 29, 30);
    u16 dim = Rgb15(22, 23, 25);
    u16 warn = Rgb15(31, 20, 8);
    // the margins are 16 px; a 10 px font sits on y 1 and 177
    const int topY = 1;
    const int bottomY = 177;
    drawShadowedText(dst, 9, topY, 150, info.topLeft, text, info.font, GbaTextAlign::Left);
    drawShadowedText(dst, 247, topY, 90, info.topRight, dim, info.font, GbaTextAlign::Right);

    if (info.bottomCenter)
    {
        u16 gold = Rgb15(31, 27, 10);
        drawShadowedText(dst, 128, bottomY, 200, info.bottomCenter, gold, info.font, GbaTextAlign::Center);
    }
    else
    {
        drawShadowedText(dst, 9, bottomY, 110, info.bottomLeft,
            info.warnBottomLeft ? warn : dim, info.font, GbaTextAlign::Left);
        drawShadowedText(dst, 247, bottomY, 130, info.bottomRight, dim, info.font, GbaTextAlign::Right);
    }
}

bool gbaBorder_loadBmp(const char* path, u16* dst)
{
    File file;
    if (file.Open(path, FA_READ | FA_OPEN_EXISTING) != FR_OK)
        return false;
    u8 header[54];
    if (!file.ReadExact(header, sizeof(header)) || header[0] != 'B' || header[1] != 'M')
        return false;
    u32 dataOffset = header[10] | (header[11] << 8) | (header[12] << 16) | (header[13] << 24);
    s32 width = header[18] | (header[19] << 8) | (header[20] << 16) | (header[21] << 24);
    s32 height = header[22] | (header[23] << 8) | (header[24] << 16) | (header[25] << 24);
    u16 bpp = header[28] | (header[29] << 8);
    u32 compression = header[30] | (header[31] << 8) | (header[32] << 16) | (header[33] << 24);
    bool bottomUp = height > 0;
    if (height < 0)
        height = -height;
    if (width != 256 || height != 192 || bpp != 24 || compression != 0)
        return false;
    if (file.Seek(dataOffset) != FR_OK)
        return false;
    // 256 px of 3 bytes: rows need no padding
    static u8 row[256 * 3];
    for (int y = 0; y < 192; y++)
    {
        if (!file.ReadExact(row, sizeof(row)))
            return false;
        int dy = bottomUp ? 191 - y : y;
        u16* line = dst + dy * 256;
        for (int x = 0; x < 256; x++)
            line[x] = Rgb15(row[x * 3 + 2] >> 3, row[x * 3 + 1] >> 3, row[x * 3] >> 3);
    }
    return true;
}
