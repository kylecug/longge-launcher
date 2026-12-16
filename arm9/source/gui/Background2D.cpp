#include "common.h"
#include <libtwl/dma/dmaNitro.h>
#include "Background2D.h"

#define BG_PALETTE_15   0x050001E0

void Background2D::VBlankIrq()
{
    sVBlankCount++;
    // stopping an hblank dma is safe during vblank
    dma_ntrStopDirect(0);
    const u16* table = ((sVBlankCount & 1) && sTableAlt) ? sTableAlt : sTable;
    if (!table)
        return;
    // line 0's colors go straight in; the dma writes each next line's in the
    // hblank before it, from line 1 to 191
    vu32* pltt = (vu32*)BG_PALETTE_15;
    const u32* line0 = (const u32*)table;
    for (int i = 0; i < 8; i++)
        pltt[i] = line0[i];
    REG_DMA0SAD = (u32)(table + 16);
    REG_DMA0DAD = BG_PALETTE_15;
    REG_DMA0CNT = DMACNT_ENABLE | DMACNT_MODE_HBLANK | DMACNT_REPEAT | DMACNT_32BIT
        | DMACNT_SRC_MODE_INCREMENT | DMACNT_DST_MODE_INCREMENT_RELOAD | DMACNT_COUNT(8);
}
