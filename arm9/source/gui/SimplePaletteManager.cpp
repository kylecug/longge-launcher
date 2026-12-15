#include "common.h"
#include <string.h>
#include <nds/arm9/cache.h>
#include <libtwl/dma/dmaNitro.h>
#include "SimplePaletteManager.h"

u32 SimplePaletteManager::AllocRow(const IPalette& palette, int yStart, int yEnd)
{
    u16 colors[16];
    palette.GetColors(colors);
    for (u32 row = _idxOffset; row < _curRow; row++)
    {
        if (memcmp(_palette[row], colors, sizeof(colors)) == 0)
            return row;
    }
    if (_curRow >= 16)
    {
        LOG_FATAL("Out of sub screen palette rows\n");
        return 15;
    }
    u32 rowIdx = _curRow++;
    memcpy(_palette[rowIdx], colors, sizeof(colors));
    return rowIdx;
}

void SimplePaletteManager::Apply(vu16* dst)
{
    if (_idxOffset > 0 && _curRow == _idxOffset)
        return;

    u32 rows = _idxOffset == 0 ? 16 : _curRow - _idxOffset;
    dst += _idxOffset * 16;
    DC_FlushRange(_palette[_idxOffset], rows * 16 * 2);
    dma_ntrCopy32(3, _palette[_idxOffset], dst, rows * 16 * 2);
}