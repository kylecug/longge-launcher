#include "common.h"
#include <stdlib.h>
#include <string.h>
#include <libtwl/mem/memVram.h>
#include <libtwl/gfx/gfx.h>
#include <libtwl/gfx/gfxPalette.h>
#include <libtwl/gfx/gfxBackground.h>
#include <libtwl/sys/sysPower.h>
#include <nds/input.h>
#include "VBlank.h"
#include "KeySounds.h"
#include "longge_bin.h"
#include "longge-boot_bin.h"
#include "longge-sleep_bin.h"
#include "LonggeAnim.h"

// The artwork is the one of the Longge SuperFW (tools/longge/gen.py there): "span rows"
// images for a 240x160 screen, colors 1..7 over a background of palette entry 0.
//   "LGB1", u16 nframes, u16 reserved, u16 palette[8] (BGR555), u8 text_y, line_y, ver_y, grey,
//   u32 text_off, u32 frame_off[nframes]
// An image is: u8 x0, u8 y0, u8 h, then h rows of: u8 ntok, ntok tokens, a token being
// (color << 5) | (len - 1); color 0 skips len pixels.
namespace
{
    struct Header
    {
        char magic[4];
        u16 frameCount;
        u16 reserved;
        u16 palette[8];
        u8 textY;
        u8 lineY;
        u8 versionY;
        u8 grey;
        u32 offsets[];
    };

    // 240x160 centred on 256x192
    constexpr int kOffsetX = 8;
    constexpr int kOffsetY = 16;

    // The page in 4 bit tiles, in tile order: 32 x 24 tiles of 32 bytes.
    constexpr u32 kTileColumns = 32;
    constexpr u32 kTileRows = 24;
    constexpr u32 kPageBytes = kTileColumns * kTileRows * 32;       // 0x6000
    constexpr u32 kPageMapOffset = kPageBytes;                      // 2 KB map after the tiles
    constexpr u32 kMapBytes = 2048;
    constexpr u32 kUsedVramBytes = kPageMapOffset + kMapBytes;      // 0x6800
    constexpr u32 kPageMapBase = kPageMapOffset / 0x800;            // 12

    // The boot page it is reduced to: what the browser leaves alone in VRAM C
    // (it uses 0x3800 and up).
    constexpr u32 kBootTilesMax = 0x3000 / 32;                      // 384
    constexpr u32 kBootMapOffset = 0x3000;
    constexpr u32 kBootMapBase = kBootMapOffset / 0x800;            // 6

    constexpr u32 kBlankColor = 8;      // the background, kept apart from the transparent 0
    constexpr u32 kBlankTile = 0x88888888;
    // The 16 colors are palette 15 of the plain background palette (entries 240 to 255), which the
    // browser's own top screen leaves alone while the boot page is still fading out
    constexpr u32 kPaletteNumber = 15;
    constexpr u32 kPaletteBase = kPaletteNumber * 16;
    constexpr u16 kMapPalette = (u16)(kPaletteNumber << 12);
    constexpr u32 kSoundRate = 13379;
    constexpr u32 kSoundPad = 2048;                 // silence the samples end with

    constexpr u32 kBg1Opaque = 0x40000000 | 0x00010000 | 0x0200;   // ext palettes, graphics display, BG1

    const Header* getHeader()
    {
        const Header* header = (const Header*)longge_bin;
        if (memcmp(header->magic, "LGB1", 4) != 0 || header->frameCount == 0)
            return nullptr;
        return header;
    }

    inline void putPixel(u8* page, int x, int y, u32 color)
    {
        if ((unsigned)x >= 256 || (unsigned)y >= 192)
            return;
        u8* p = &page[(((y >> 3) * kTileColumns + (x >> 3)) << 5) + ((y & 7) << 2) + ((x & 7) >> 1)];
        if (x & 1)
            *p = (u8)((*p & 0x0F) | (color << 4));
        else
            *p = (u8)((*p & 0xF0) | color);
    }

    void clearPage(u8* page)
    {
        u32* p = (u32*)page;
        for (u32 i = 0; i < kPageBytes / 4; i++)
            p[i] = kBlankTile;
    }

    void drawImage(u8* page, const u8* image)
    {
        int x0 = image[0] + kOffsetX;
        int y = image[1] + kOffsetY;
        u32 rows = image[2];
        image += 3;
        for (; rows; rows--, y++)
        {
            int x = x0;
            for (u32 n = *image++; n; n--)
            {
                u32 token = *image++;
                u32 color = token >> 5;
                u32 length = (token & 31) + 1;
                if (color)
                {
                    for (u32 i = 0; i < length; i++)
                        putPixel(page, x + (int)i, y, color);
                }
                x += (int)length;
            }
        }
    }

    // 16 bit or wider writes only: the page goes to VRAM in words
    void copyToVram(u32 offset, const void* source, u32 bytes)
    {
        const u32* src = (const u32*)source;
        vu32* dst = (vu32*)((u8*)GFX_BG_SUB + offset);
        for (u32 i = 0; i < bytes / 4; i++)
            dst[i] = src[i];
    }

    void copyFromVram(void* destination, u32 offset, u32 bytes)
    {
        u32* dst = (u32*)destination;
        const vu32* src = (const vu32*)((u8*)GFX_BG_SUB + offset);
        for (u32 i = 0; i < bytes / 4; i++)
            dst[i] = src[i];
    }

    // Tiles 0..767 in order, and the map to match: the page as a bitmap
    void writePageMap()
    {
        u16* map = (u16*)malloc(kMapBytes);
        if (!map)
            return;
        memset(map, 0, kMapBytes);
        for (u32 ty = 0; ty < kTileRows; ty++)
        {
            for (u32 tx = 0; tx < kTileColumns; tx++)
                map[ty * 32 + tx] = (u16)((ty * kTileColumns + tx) | kMapPalette);
        }
        copyToVram(kPageMapOffset, map, kMapBytes);
        free(map);
    }

    // 16 color tiles read the plain background palette (palette 0 of the map entries), not the
    // extended one, which only 256 color backgrounds use
    void writePalette(const Header* header)
    {
        for (u32 i = 0; i < 16; i++)
            GFX_PLTT_BG_SUB[kPaletteBase + i] = 0x7FFF;
        for (u32 i = 1; i < 8; i++)
            GFX_PLTT_BG_SUB[kPaletteBase + i] = header->palette[i];
        GFX_PLTT_BG_SUB[kPaletteBase + kBlankColor] = header->palette[0];
        // the backdrop, behind everything
        GFX_PLTT_BG_SUB[0] = header->palette[0];
    }

    void setRegisters(u32 dispcnt, u32 mapBase)
    {
        REG_DISPCNT_SUB = dispcnt;
        REG_BG1HOFS_SUB = 0;
        REG_BG1VOFS_SUB = 0;
        REG_BG1CNT_SUB = (u16)(mapBase << 8);
        REG_BLDCNT_SUB = 0x3D42;
        REG_BLDALPHA_SUB = 0x10;
    }

    void present(const u8* page)
    {
        VBlank::Wait();
        copyToVram(0, page, kPageBytes);
    }

    // What a boot or sleep run needs besides the page
    struct Run
    {
        const Header* header;
        u8* page;
        bool idle;
        u32 keysAtStart;
        bool skipped;
        bool aborted;
    };

    // Waits n frames; true when the run is over: a key ended the idle animation. At boot a
    // key only makes the rest quick.
    bool hold(Run& run, u32 frames)
    {
        while (frames--)
        {
            if (run.skipped)
                return false;
            VBlank::Wait();
            if (!run.idle && LonggeAnim::sFrameHook)
                LonggeAnim::sFrameHook();
            u32 keys = ~REG_KEYINPUT & 0x3FF & ~run.keysAtStart;
            if (keys)
            {
                if (run.idle)
                {
                    run.aborted = true;
                    return true;
                }
                run.skipped = true;
                KeySounds::StopSample();
                return false;
            }
        }
        return false;
    }

    // The whole animation. Draws into run.page and shows it a frame after, in the pace of 30 a
    // second. Returns true when it ended early (idle only).
    bool animate(Run& run)
    {
        const Header* header = run.header;
        const u8* base = (const u8*)header;
        u32 count = header->frameCount;
        for (u32 f = 0; f < count; f++)
        {
            if (run.skipped)
                f = count - 1;
            clearPage(run.page);
            drawImage(run.page, &base[header->offsets[1 + f]]);
            if (!run.skipped)
                present(run.page);
            else
                copyToVram(0, run.page, kPageBytes);
            if (hold(run, 2))
                return true;
        }

        // "longge." under the dragon
        const u8* text = &base[header->offsets[0]];
        drawImage(run.page, text);
        present(run.page);
        if (hold(run, 8))
            return true;

        // the red line, drawn from the left in eight steps, under the text
        int width = 240 - 2 * text[0];
        int left = kOffsetX + (240 - width) / 2;
        for (int step = 1; step <= 8; step++)
        {
            for (int x = left + width * (step - 1) / 8; x < left + width * step / 8; x++)
            {
                putPixel(run.page, x, kOffsetY + header->lineY, 3);
                putPixel(run.page, x, kOffsetY + header->lineY + 1, 3);
            }
            present(run.page);
            if (hold(run, 2))
                return true;
        }
        if (run.skipped)
            copyToVram(0, run.page, kPageBytes);
        // half a second with the whole logo at boot, a second and a half before sleeping
        return hold(run, run.idle ? 90 : 30);
    }

    // Reduces the page to the tiles that differ, as many as fit before the browser's own
    // use of VRAM C, and shows it from there. The page in VRAM is what is on screen until then.
    bool reduceToBootPage(const u8* page)
    {
        u32* tiles = (u32*)malloc(kBootTilesMax * 32);
        u16* map = (u16*)malloc(kMapBytes);
        if (!tiles || !map)
        {
            free(tiles);
            free(map);
            return false;
        }
        memset(map, 0, kMapBytes);
        for (u32 i = 0; i < 8; i++)
            tiles[i] = kBlankTile;
        u32 count = 1;
        bool fits = true;
        for (u32 tile = 0; tile < kTileColumns * kTileRows && fits; tile++)
        {
            const u32* source = (const u32*)&page[tile * 32];
            u32 found = count;
            for (u32 i = 0; i < count; i++)
            {
                if (memcmp(&tiles[i * 8], source, 32) == 0)
                {
                    found = i;
                    break;
                }
            }
            if (found == count)
            {
                if (count == kBootTilesMax)
                {
                    fits = false;
                    break;
                }
                memcpy(&tiles[count * 8], source, 32);
                count++;
            }
            map[tile] = (u16)(found | kMapPalette);
        }
        if (fits)
        {
            VBlank::Wait();
            copyToVram(0, tiles, count * 32);
            copyToVram(kBootMapOffset, map, kMapBytes);
            REG_BG1CNT_SUB = (u16)(kBootMapBase << 8);
        }
        free(tiles);
        free(map);
        return fits;
    }

    // What PlayIdle changed and has to give back
    struct Saved
    {
        u32 dispcnt;
        u16 bg1cnt;
        u16 bldcnt;
        u16 bldalpha;
        u16 backdrop;
        u16 palette[16];
        u8 vram[kUsedVramBytes];
    };

    Saved* sSaved = nullptr;
}

bool LonggeAnim::IsAvailable()
{
    return getHeader() != nullptr;
}

bool LonggeAnim::Begin()
{
    const Header* header = getHeader();
    if (!header)
        return false;
    sys_setMainEngineToBottomScreen();
    writePalette(header);
    // a blank page first, so nothing of what the memory held shows
    u8* page = (u8*)malloc(kPageBytes);
    if (!page)
        return false;
    clearPage(page);
    copyToVram(0, page, kPageBytes);
    free(page);
    writePageMap();
    setRegisters(kBg1Opaque | 0x40211015, kPageMapBase);
    REG_MASTER_BRIGHT_SUB = 0;
    return true;
}

bool LonggeAnim::Play()
{
    const Header* header = getHeader();
    u8* page = (u8*)malloc(kPageBytes);
    if (!header || !page)
    {
        free(page);
        return false;
    }
    Run run { header, page, false, (u32)(~REG_KEYINPUT & 0x3FF), false, false };
    KeySounds::PlaySample(longge_boot_bin, longge_boot_bin_size & ~3u, kSoundRate);
    animate(run);
    LonggeAnim::sFrameHook = nullptr;
    bool reduced = reduceToBootPage(page);
    free(page);
    return reduced;
}

bool LonggeAnim::PlayIdle(bool sound)
{
    const Header* header = getHeader();
    if (!header || sIdleActive)
        return false;
    Saved* saved = (Saved*)malloc(sizeof(Saved));
    u8* page = (u8*)malloc(kPageBytes);
    if (!saved || !page)
    {
        free(saved);
        free(page);
        return false;
    }
    saved->dispcnt = REG_DISPCNT_SUB;
    saved->bg1cnt = REG_BG1CNT_SUB;
    saved->bldcnt = REG_BLDCNT_SUB;
    saved->bldalpha = REG_BLDALPHA_SUB;
    saved->backdrop = GFX_PLTT_BG_SUB[0];
    copyFromVram(saved->vram, 0, kUsedVramBytes);
    for (u32 i = 0; i < 16; i++)
        saved->palette[i] = GFX_PLTT_BG_SUB[kPaletteBase + i];
    sSaved = saved;
    sIdleActive = true;

    writePalette(header);
    clearPage(page);
    copyToVram(0, page, kPageBytes);
    writePageMap();
    // everything but this one background off: the browser's others and its sprites stay hidden
    setRegisters((saved->dispcnt & ~0xFF00u) | kBg1Opaque, kPageMapBase);

    Run run { header, page, true, 0, false, false };
    if (sound)
        KeySounds::PlaySample(longge_sleep_bin, longge_sleep_bin_size & ~3u, kSoundRate);
    bool aborted = animate(run);
    free(page);
    if (aborted)
    {
        KeySounds::StopSample();
        EndIdle();
    }
    return aborted;
}

void LonggeAnim::EndIdle()
{
    if (!sIdleActive || !sSaved)
        return;
    Saved* saved = sSaved;
    KeySounds::StopSample();
    copyToVram(0, saved->vram, kUsedVramBytes);
    for (u32 i = 0; i < 16; i++)
        GFX_PLTT_BG_SUB[kPaletteBase + i] = saved->palette[i];
    GFX_PLTT_BG_SUB[0] = saved->backdrop;
    REG_BG1CNT_SUB = saved->bg1cnt;
    REG_BLDCNT_SUB = saved->bldcnt;
    REG_BLDALPHA_SUB = saved->bldalpha;
    REG_DISPCNT_SUB = saved->dispcnt;
    free(saved);
    sSaved = nullptr;
    sIdleActive = false;
}
