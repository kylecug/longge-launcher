#include "common.h"
#include <string.h>
#include <libtwl/dma/dmaNitro.h>
#include "gui/OamBuilder.h"
#include "gui/OamManager.h"
#include "gui/PaletteManager.h"
#include "gui/palette/DirectPalette.h"
#include "gui/GraphicsContext.h"
#include "IconAccent.h"
#include "systemIcons.h"
#include "SystemFileIcon.h"

int SystemFileIcon::FindIconForExtension(const char* extension)
{
    if (!extension)
        return -1;
    for (const auto& entry : sSystemIconExtensions)
    {
        if (!strcasecmp(entry.extension, extension))
            return entry.icon;
    }
    return -1;
}

int SystemFileIcon::FindIconForFileName(const char* fileName)
{
    const char* dot = fileName ? strrchr(fileName, '.') : nullptr;
    return dot ? FindIconForExtension(dot + 1) : -1;
}

void SystemFileIcon::UploadGraphics()
{
    if (_vramAddress != nullptr)
    {
        dma_ntrCopy32(3, sSystemIconGfx[_iconIndex], _vramAddress, sizeof(sSystemIconGfx[0]));
    }
}

void SystemFileIcon::Draw(GraphicsContext& graphicsContext, const Rgb<8, 8, 8>& backgroundColor)
{
    if (!graphicsContext.IsVisible(Rectangle(_position, 32, 32)) || _vramAddress == nullptr)
        return;

    u32 paletteRowIdx = graphicsContext.GetPaletteManager().AllocRow(
        DirectPalette(sSystemIconPltt[_iconIndex]), _position.y, _position.y + 32);

    auto builder = OamBuilder::OamWithSize<32, 32>(_position, _vramOffset >> 7)
        .WithPalette16(paletteRowIdx)
        .WithPriority(graphicsContext.GetPriority());

    gfx_oam_entry_t* oam = graphicsContext.GetOamManager().AllocOams(1);
    builder.Build(oam[0]);
}

bool SystemFileIcon::GetAccentColor(Rgb<8, 8, 8>& accent) const
{
    return IconAccent::FromIcon4bpp(sSystemIconGfx[_iconIndex], sSystemIconPltt[_iconIndex], accent);
}
