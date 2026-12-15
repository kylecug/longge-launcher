#include "common.h"
#include <libtwl/mem/memVram.h>
#include "gui/Gx.h"
#include "gui/FrameRate.h"
#include "gui/GraphicsContext.h"
#include "gui/VramContext.h"
#include "core/math/RgbMixer.h"
#include "../material/MaterialColorScheme.h"
#include "modernPatterns.h"
#include "ModernBackgrounds.h"

// the pattern lives in texture bank A (texture slot 1, 0x20000), past the
// word the plain background uses; nothing else of this theme is there
#define PATTERN_BANK_OFFSET     0x400
#define PATTERN_TEX_ADDRESS     (0x20000 + PATTERN_BANK_OFFSET)
#define PATTERN_SIZE            32
#define SCROLL_WRAP             (PATTERN_SIZE * 16 * 60)

void ModernMainBackground::Update()
{
    _palette->Tick();
    const auto& look = _palette->GetLook();
    if (look.patternScrollX || look.patternScrollY)
    {
        int perFrame = FrameRate::Frames(60) != 60 ? 48 : 60;
        _scrollX = (_scrollX + look.patternScrollX * perFrame) % SCROLL_WRAP;
        _scrollY = (_scrollY + look.patternScrollY * perFrame) % SCROLL_WRAP;
        if (_scrollX < 0)
            _scrollX += SCROLL_WRAP;
        if (_scrollY < 0)
            _scrollY += SCROLL_WRAP;
    }
}

static inline void vertex(int x, int y, int depth)
{
    REG_GX_VTX_16 = GX_VTX_PACK(x << 6, y << 3);
    REG_GX_VTX_16 = depth << 6;
}

void ModernMainBackground::Draw(GraphicsContext& graphicsContext)
{
    const auto& look = _palette->GetLook();
    const auto top = _materialColorScheme->inverseOnSurface;
    const auto bottom = look.hasColors ? look.backgroundBottom : top;

    Gx::MtxIdentity();
    Gx::PolygonAttr(GX_LIGHTMASK_NONE, GX_POLYGON_MODE_MODULATE, GX_DISPLAY_MODE_FRONT,
        false, false, false, GX_DEPTH_FUNC_LESS, false, 31, 0);
    Gx::TexImageParam(0, false, false, false, false, GX_TEXSIZE_8,
        GX_TEXSIZE_8, GX_TEXFMT_NONE, false, GX_TEXGEN_NONE);
    Gx::Begin(GX_PRIMITIVE_QUAD);
    Gx::Color(Rgb<5, 5, 5>(top));
    vertex(0, 0, 500);
    Gx::Color(Rgb<5, 5, 5>(bottom));
    vertex(0, 192, 500);
    vertex(256, 192, 500);
    Gx::Color(Rgb<5, 5, 5>(top));
    vertex(256, 0, 500);
    Gx::End();

    if (!_patternLoaded)
        return;

    // a see-through tint of the pattern; an id of its own, so the rows'
    // see-through parts still draw over it
    Gx::PolygonAttr(GX_LIGHTMASK_NONE, GX_POLYGON_MODE_MODULATE, GX_DISPLAY_MODE_FRONT,
        false, false, false, GX_DEPTH_FUNC_LESS, false, look.patternAlpha, 40);
    Gx::TexImageParam(PATTERN_TEX_ADDRESS >> 3, true, true, false, false, GX_TEXSIZE_32,
        GX_TEXSIZE_32, GX_TEXFMT_A5I3, false, GX_TEXGEN_NONE);
    Gx::TexPlttBase(_patternPlttOffset >> 4);
    Gx::Color(Rgb<5, 5, 5>(look.patternColor));
    // texture coordinates in 1/16 texel
    const int s0 = -(_scrollX / 60);
    const int t0 = -(_scrollY / 60);
    Gx::Begin(GX_PRIMITIVE_QUAD);
    gx_texCoord(s0, t0);
    vertex(0, 0, 499);
    gx_texCoord(s0, t0 + 192 * 16);
    vertex(0, 192, 499);
    gx_texCoord(s0 + 256 * 16, t0 + 192 * 16);
    vertex(256, 192, 499);
    gx_texCoord(s0 + 256 * 16, t0);
    vertex(256, 0, 499);
    Gx::End();
}

void ModernMainBackground::LoadResources(const ITheme& theme, const VramContext& vramContext)
{
    MaterialMainBackground::LoadResources(theme, vramContext);
    _patternLoaded = false;
    const auto& look = _palette->GetLook();
    int index = (int)look.pattern - 1;
    auto plttManager = vramContext.GetTexPlttVramManager();
    if (index < 0 || index >= MODERN_PATTERN_COUNT || !plttManager)
        return;

    mem_setVramAMapping(MEM_VRAM_AB_LCDC);
    const u16* src = (const u16*)sModernPatterns[index];
    vu16* dst = (vu16*)(0x06800000 + PATTERN_BANK_OFFSET);
    for (int i = 0; i < PATTERN_SIZE * PATTERN_SIZE / 2; i++)
        dst[i] = src[i];
    mem_setVramAMapping(MEM_VRAM_AB_TEX_SLOT_1);

    _patternPlttOffset = plttManager->Alloc(16);
    mem_setVramEMapping(MEM_VRAM_E_LCDC);
    vu16* pltt = plttManager->GetVramAddress(_patternPlttOffset);
    for (int i = 0; i < 8; i++)
        pltt[i] = 0x7FFF;
    mem_setVramEMapping(MEM_VRAM_E_TEX_PLTT_SLOT_0123);
    _patternLoaded = true;
}

void ModernSubBackground::UploadGradient()
{
    const auto& look = _palette->GetLook();
    mem_setVramHMapping(MEM_VRAM_H_LCDC);
    if (look.hasTopColors)
    {
        // the theme's own colors, with a breath of the accent at the far end
        auto to = RgbMixer::Lerp(look.topTo, _materialColorScheme->primary, look.followIcon ? 18 : 0, 100);
        RgbMixer::MakeGradientPalette((u16*)0x06898020, look.topFrom, to);
    }
    else
    {
        RgbMixer::MakeGradientPalette((u16*)0x06898020,
            _materialColorScheme->inverseOnSurface, _materialColorScheme->secondaryContainer);
    }
    mem_setVramHMapping(MEM_VRAM_H_SUB_BG_EXT_PLTT_SLOT_0123);
}

void ModernSubBackground::LoadResources(const ITheme& theme, const VramContext& vramContext)
{
    MaterialSubBackground::LoadResources(theme, vramContext);
    UploadGradient();
}

void ModernSubBackground::VBlank()
{
    MaterialSubBackground::VBlank();
    if (_palette->ConsumeSubScreenChange())
        UploadGradient();
}
