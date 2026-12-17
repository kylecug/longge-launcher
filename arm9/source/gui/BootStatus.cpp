#include "common.h"
#include <string.h>
#include <libtwl/gfx/gfx.h>
#include <libtwl/gfx/gfxPalette.h>
#include "core/math/ColorConverter.h"
#include "core/mini-printf.h"
#include "gui/font/nitroFont2.h"
#include "classicUi/ClassicText.h"
#include "FusionPixel-Latin-12_nft2.h"
#include "VBlank.h"
#include "BootStatus.h"

#define R_DISPCNT       (*(vu32*)0x04000000)
#define R_BG3CNT        (*(vu16*)0x0400000E)
#define R_BG3HOFS       (*(vu16*)0x0400001C)
#define R_BG3VOFS       (*(vu16*)0x0400001E)
#define BG3_ON          0x0800

#define TILE_BASE       7                   // 0x1C000
#define MAP_BASE        15                  // 0x7800
#define BANK            15                  // the palette bank of the text and the bar
#define BLOCK_TOP       120                 // the block's first screen line (tile row 15)
#define BLOCK_ROWS      6                   // in tile rows: 48 lines
#define BLOCK_W         256
#define BLOCK_H         (BLOCK_ROWS * 8)
#define MARGIN          10

namespace
{
    alignas(4) u8 sCoverage[BLOCK_W * BLOCK_H];
    alignas(4) u8 sTiles[BLOCK_ROWS * 32 * 32];
    bool sOn = false;
    bool sPending = false;

    const nft2_header_t* Font()
    {
        return (const nft2_header_t*)FusionPixel_Latin_12_nft2;
    }

    u16 Color(int r, int g, int b)
    {
        return ColorConverter::ToGBGR565(Rgb<8, 8, 8>(r, g, b));
    }

    void Pixel(int x, int y, int color)
    {
        u8* b = sTiles + ((y >> 3) * 32 + (x >> 3)) * 32 + (y & 7) * 4 + ((x & 7) >> 1);
        *b = (x & 1) ? (u8)((*b & 0x0F) | (color << 4)) : (u8)((*b & 0xF0) | color);
    }

    // time as seconds with a tenth: "12.3 s"
    void FormatTime(char* out, int size, u32 ms)
    {
        mini_snprintf(out, size, "%u.%u s", (unsigned)(ms / 1000), (unsigned)((ms / 100) % 10));
    }
}

u32 BootStatus::ElapsedMs()
{
    return VBlank::GetFrames() * 1000 / 60;
}

void BootStatus::Begin()
{
    // palette: 1..4 the text from the page's white to grey, 5 the bar, 6 its track
    vu16* pal = GFX_PLTT_BG_MAIN + BANK * 16;
    pal[0] = 0;
    pal[1] = Color(214, 216, 222);
    pal[2] = Color(170, 174, 184);
    pal[3] = Color(130, 134, 146);
    pal[4] = Color(96, 100, 112);
    pal[5] = Color(60, 120, 220);
    pal[6] = Color(226, 228, 233);

    // tile 0 stays clear, the map names the block's tiles in tile rows 15 to 20
    vu32* tile0 = (vu32*)(0x06000000 + TILE_BASE * 0x4000);
    for (int i = 0; i < 8; i++)
        tile0[i] = 0;
    vu16* map = (vu16*)(0x06000000 + MAP_BASE * 0x800);
    for (int i = 0; i < 32 * 32; i++)
        map[i] = 0;
    for (int ty = 0; ty < BLOCK_ROWS; ty++)
        for (int tx = 0; tx < 32; tx++)
            map[(BLOCK_TOP / 8 + ty) * 32 + tx] = (u16)((1 + ty * 32 + tx) | (BANK << 12));
    sOn = true;
}

void BootStatus::End()
{
    sOn = false;
    R_DISPCNT = R_DISPCNT & ~(u32)BG3_ON;
}

void BootStatus::Show(int stepNo, int stepCount, const char* name, const char* detail, int percent)
{
    if (!sOn)
        return;
    if (percent < 0)
        percent = 0;
    if (percent > 100)
        percent = 100;
    classic::Coverage cov { sCoverage, BLOCK_W, BLOCK_H };
    cov.Clear();
    char text[80];
    char16_t text16[80];
    const nft2_header_t* font = Font();
    const int lineH = classic::LineHeight(font);

    // the step and what is going on
    mini_snprintf(text, sizeof(text), "[%d/%d] %s", stepNo, stepCount, name);
    classic::Utf8To16(text, text16, 80);
    classic::Draw(cov, font, text16, MARGIN, 2);

    // the numbers, and at the right the percentage and the time
    classic::Utf8To16(detail ? detail : "", text16, 80);
    classic::Draw(cov, font, text16, MARGIN, 4 + lineH);
    char clock[16];
    FormatTime(clock, sizeof(clock), ElapsedMs());
    mini_snprintf(text, sizeof(text), "%d%%  %s", percent, clock);
    classic::Utf8To16(text, text16, 80);
    classic::Draw(cov, font, text16, BLOCK_W - MARGIN - classic::Measure(font, text16), 4 + lineH);

    // into tiles: the text in four shades, then the bar
    memset(sTiles, 0, sizeof(sTiles));
    for (int y = 0; y < BLOCK_H; y++)
        for (int x = 0; x < BLOCK_W; x++)
        {
            int c = sCoverage[y * BLOCK_W + x];
            if (c)
                Pixel(x, y, (c + 3) >> 2);
        }
    const int barY = 6 + 2 * lineH + 2;
    const int barW = BLOCK_W - 2 * MARGIN;
    for (int y = barY; y < barY + 4 && y < BLOCK_H; y++)
        for (int x = 0; x < barW; x++)
            Pixel(MARGIN + x, y, x < barW * percent / 100 ? 5 : 6);

    sPending = true;
}

void BootStatus::Flush()
{
    if (!sOn || !sPending)
        return;
    sPending = false;
    vu32* dst = (vu32*)(0x06000000 + TILE_BASE * 0x4000 + 32);
    const u32* src = (const u32*)sTiles;
    for (u32 i = 0; i < sizeof(sTiles) / 4; i++)
        dst[i] = src[i];
    R_BG3CNT = (u16)(0 | (TILE_BASE << 2) | (MAP_BASE << 8));
    R_BG3HOFS = 0;
    R_BG3VOFS = 0;
    R_DISPCNT = R_DISPCNT | BG3_ON;
}
