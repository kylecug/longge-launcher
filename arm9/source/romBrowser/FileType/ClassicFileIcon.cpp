#include "common.h"
#include <string.h>
#include <libtwl/dma/dmaNitro.h>
#include "gui/OamBuilder.h"
#include "gui/OamManager.h"
#include "gui/PaletteManager.h"
#include "gui/palette/DirectPalette.h"
#include "gui/GraphicsContext.h"
#include "IconAccent.h"
#include "classicIcons.h"
#include "ClassicFileIcon.h"

void ClassicFileIcon::UploadGraphics()
{
    if (_vramAddress != nullptr)
        dma_ntrCopy32(3, sClassicIconGfx[_iconIndex], _vramAddress, sizeof(sClassicIconGfx[0]));
}

void ClassicFileIcon::Draw(GraphicsContext& graphicsContext, const Rgb<8, 8, 8>& backgroundColor)
{
    if (!graphicsContext.IsVisible(Rectangle(_position, 32, 32)) || _vramAddress == nullptr)
        return;

    u32 paletteRowIdx = graphicsContext.GetPaletteManager().AllocRow(
        DirectPalette(sClassicIconPltt[_iconIndex]), _position.y, _position.y + 32);

    auto builder = OamBuilder::OamWithSize<32, 32>(_position, _vramOffset >> 7)
        .WithPalette16(paletteRowIdx)
        .WithPriority(graphicsContext.GetPriority());

    gfx_oam_entry_t* oam = graphicsContext.GetOamManager().AllocOams(1);
    builder.Build(oam[0]);
}

bool ClassicFileIcon::GetAccentColor(Rgb<8, 8, 8>& accent) const
{
    return IconAccent::FromIcon4bpp(sClassicIconGfx[_iconIndex], sClassicIconPltt[_iconIndex], accent);
}
