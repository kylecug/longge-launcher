#include "common.h"
#include <libtwl/mem/memVram.h>
#include "core/math/RgbMixer.h"
#include "../material/MaterialColorScheme.h"
#include "ModernBackgrounds.h"

void ModernSubBackground::VBlank()
{
    MaterialSubBackground::VBlank();
    if (_palette->ConsumeSubScreenChange())
    {
        mem_setVramHMapping(MEM_VRAM_H_LCDC);
        RgbMixer::MakeGradientPalette((u16*)0x06898020,
            _materialColorScheme->inverseOnSurface, _materialColorScheme->secondaryContainer);
        mem_setVramHMapping(MEM_VRAM_H_SUB_BG_EXT_PLTT_SLOT_0123);
    }
}
