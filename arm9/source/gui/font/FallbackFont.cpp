#include "common.h"
#include <stdlib.h>
#include <malloc.h>
#include <string.h>
#include <stdio.h>
#include <strings.h>
#include "fat/File.h"
#include "nitroFont2.h"
#include "FallbackFont.h"

// the nft2 header is 20 bytes, followed by the glyph table, the char map and the glyph data
#define NFT2_HEADER_SIZE    20
#define MAX_FONT_SIZE       (2 * 1024 * 1024)

static bool sLoaded = false;
static void* sData = nullptr;
static int sSize = 0;

bool fallbackFont_isLoaded()
{
    return sLoaded;
}

// Static, not on the stack: main() runs on the DTCM stack, and the ARM7 that
// does the card reads can't see DTCM. A FIL on the stack makes the ARM7 write
// the partial sectors into whatever main RAM sits behind the DTCM address.
static File sFontFile;

static bool install(void* data, u32 size);

bool fallbackFont_load(const char* path)
{
    File& file = sFontFile;
    if (file.Open(path, FA_READ | FA_OPEN_EXISTING) != FR_OK)
    {
        return false;
    }

    u32 size = file.GetSize();
    if (size < NFT2_HEADER_SIZE || size > MAX_FONT_SIZE)
    {
        file.Close();
        return false;
    }

    // the glyph tables are read as 32 bit values, so the data needs to be aligned
    void* data = memalign(32, (size + 31) & ~31);
    if (!data)
    {
        LOG_DEBUG("Not enough memory for the fallback font\n");
        file.Close();
        return false;
    }

    bool readOk = file.ReadExact(data, size);
    file.Close();
    if (!readOk)
    {
        free(data);
        return false;
    }
    return install(data, size);
}

// Checks, unpacks and puts in place a font read whole into data (which is freed when it won't do).
static bool install(void* data, u32 size)
{
    nft2_header_t* font = (nft2_header_t*)data;
    // the pointers in the header are still offsets until the font is unpacked
    if (font->signature != NFT2_SIGNATURE
        || (u32)font->glyphInfoPtr >= size
        || (u32)font->charMapPtr >= size
        || (u32)font->glyphDataPtr >= size
        || font->glyphCount == 0
        || (u32)font->glyphInfoPtr + font->glyphCount * sizeof(nft2_glyph_t) > size)
    {
        free(data);
        return false;
    }

    if (!nft2_unpack(font))
    {
        free(data);
        return false;
    }

    // the font loaded before goes once the new one is in place
    void* old = sData;
    nft2_setFallbackFont(font);
    sData = data;
    sSize = 0;
    free(old);
    sLoaded = true;
    LOG_DEBUG("Loaded the fallback font (%u glyphs)\n", font->glyphCount);
    return true;
}

// The load in steps: the file stays open between them
static void* sStepData = nullptr;
static u32 sStepSize = 0;
static u32 sStepPos = 0;
static int sStepPx = 0;

bool fallbackFont_beginLoadSize(int px, u32& total)
{
    total = 0;
    if (px <= 0 || px == sSize || sStepData)
        return false;
    char path[48];
    snprintf(path, sizeof(path), "/_pico/fonts/%dpx.nft2", px);
    File& file = sFontFile;
    if (file.Open(path, FA_READ | FA_OPEN_EXISTING) != FR_OK)
        return false;
    u32 size = file.GetSize();
    void* data = (size >= NFT2_HEADER_SIZE && size <= MAX_FONT_SIZE) ? memalign(32, (size + 31) & ~31) : nullptr;
    if (!data)
    {
        file.Close();
        return false;
    }
    sStepData = data;
    sStepSize = size;
    sStepPos = 0;
    sStepPx = px;
    total = size;
    return true;
}

int fallbackFont_loadStep(u32 bytes, u32& done)
{
    done = sStepPos;
    if (!sStepData)
        return -1;
    File& file = sFontFile;
    u32 n = sStepSize - sStepPos < bytes ? sStepSize - sStepPos : bytes;
    if (n && !file.ReadExact((u8*)sStepData + sStepPos, n))
    {
        file.Close();
        free(sStepData);
        sStepData = nullptr;
        return -1;
    }
    sStepPos += n;
    done = sStepPos;
    if (sStepPos < sStepSize)
        return 0;
    file.Close();
    void* data = sStepData;
    sStepData = nullptr;
    if (!install(data, sStepSize))
        return -1;
    sSize = sStepPx;
    return 1;
}

int fallbackFont_getSize()
{
    return sSize;
}

int fallbackFont_loadSize(int px)
{
    if (px > 0 && px == sSize)
        return px;
    char path[48];
    const int tries[2] = { px, 12 };
    for (int i = 0; i < 2; i++)
    {
        if (tries[i] <= 0)
            continue;
        snprintf(path, sizeof(path), "/_pico/fonts/%dpx.nft2", tries[i]);
        if (fallbackFont_load(path))
        {
            sSize = tries[i];
            return sSize;
        }
    }
    if (sLoaded)
        return sSize;
    return fallbackFont_load("/_pico/fonts/cjk.nft2") ? (sSize = 12) : 0;
}

int fallbackFont_listSizes(int* sizes, int max)
{
    DIR dir;
    FILINFO info;
    int count = 0;
    if (f_opendir(&dir, "/_pico/fonts") != FR_OK)
        return 0;
    while (count < max && f_readdir(&dir, &info) == FR_OK && info.fname[0])
    {
        int px = atoi(info.fname);
        const char* tail = strchr(info.fname, 'p');
        if (px > 0 && px < 64 && tail && !strcasecmp(tail, "px.nft2"))
            sizes[count++] = px;
    }
    f_closedir(&dir);
    for (int i = 1; i < count; i++)
        for (int j = i; j > 0 && sizes[j] < sizes[j - 1]; j--)
        {
            int t = sizes[j]; sizes[j] = sizes[j - 1]; sizes[j - 1] = t;
        }
    return count;
}
