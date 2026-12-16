#include "common.h"
#include <libtwl/mem/memVram.h>
#include "gui/Gx.h"
#include "gui/FrameRate.h"
#include "gui/GraphicsContext.h"
#include "gui/Render2D.h"
#include "gui/Background2D.h"
#include <nds/arm9/cache.h>
#include <nds/arm9/background.h>
#include <libtwl/dma/dmaNitro.h>
#include "core/math/ColorConverter.h"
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

// The 2D background: background 3, 16 colors from palette 15, its pattern
// tiles past the dialog's maps in background vram (see DialogPresenter, which
// keeps its tiles under 0x4000 and its maps at 0x4000 to 0x57FF)
#define BG2D_TILE_BASE          1                       // 0x4000
#define BG2D_TILES_ADDRESS      (0x06000000 + 0x6000)   // tile 256 of the base
#define BG2D_FIRST_TILE         256
#define BG2D_MAP_BASE           14                      // 0x7000
#define BG2D_MAP_ADDRESS        (0x06000000 + 0x7000)
#define BG2D_PALETTE            15

// A glass sheen over the page: the top 28 lines lighten a little and the last 20 darken, the
// way a pane catches light at one edge. Part of the background's line colors in 2D, and a few
// see-through strips over the quad in 3D (the same amounts, as far as the polygon alpha goes).
#define SHEEN_TOP_LINES     28
#define SHEEN_BOTTOM_LINES  20

/// @brief How far line y goes toward white (positive) or black (negative), of 256.
static inline int sheenAt(int y)
{
    if (y < SHEEN_TOP_LINES)
        return (SHEEN_TOP_LINES - y) / 2;
    if (y >= 192 - SHEEN_BOTTOM_LINES)
        return -(y - (192 - SHEEN_BOTTOM_LINES) + 1) / 2;
    return 0;
}

static inline Rgb<8, 8, 8> withSheen(const Rgb<8, 8, 8>& c, int y)
{
    const int t = sheenAt(y);
    if (t > 0)
        return Rgb<8, 8, 8>(c.r + ((255 - c.r) * t >> 8), c.g + ((255 - c.g) * t >> 8), c.b + ((255 - c.b) * t >> 8));
    if (t < 0)
        return Rgb<8, 8, 8>(c.r + (c.r * t >> 8), c.g + (c.g * t >> 8), c.b + (c.b * t >> 8));
    return c;
}

/// @brief The line colors, two tables so one can be made while the dma reads the other.
// [which of the two][the frame it is for: plain rounding down, then lifted] - see Render2D::DitherChannel
alignas(32) static u16 sLineColors2D[2][2][Background2D::kTableLines * 16];

ModernMainBackground::~ModernMainBackground()
{
    if (_active2D)
    {
        Background2D::sTable = nullptr;
        Background2D::sTableAlt = nullptr;
    }
}

void ModernMainBackground::Update()
{
    _palette->Tick();
    Update2D();
    const auto& look = _palette->GetLook();
    if (look.patternScrollX || look.patternScrollY)
    {
        int perFrame = FrameRate::PerFrame(60);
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
    // in 2D, background 3 has it all (see VBlank)
    if (Render2D::sEnabled)
        return;

    const auto& look = _palette->GetLook();
    const auto top = _materialColorScheme->inverseOnSurface;
    const auto bottom = look.hasColors ? look.backgroundBottom : top;

    Gx::MtxIdentity();
    Gx::PolygonAttr(GX_LIGHTMASK_NONE, GX_POLYGON_MODE_MODULATE, GX_DISPLAY_MODE_FRONT,
        false, false, false, GX_DEPTH_FUNC_LESS, false, 31, 0);
    Gx::TexImageParam(0, false, false, false, false, GX_TEXSIZE_8,
        GX_TEXSIZE_8, GX_TEXFMT_NONE, false, GX_TEXGEN_NONE);
    // the two ends of the gradient round the other way every frame (see Render2D)
    const int phase = Background2D::sVBlankCount & 1;
    Gx::Begin(GX_PRIMITIVE_QUAD);
    Gx::Color(Render2D::ToRgb5Dithered(top, phase));
    vertex(0, 0, 500);
    Gx::Color(Render2D::ToRgb5Dithered(bottom, phase));
    vertex(0, 192, 500);
    vertex(256, 192, 500);
    Gx::Color(Render2D::ToRgb5Dithered(top, phase));
    vertex(256, 0, 500);
    Gx::End();

    // the sheen: strips of 4 lines, white at the top and black at the bottom, their alpha
    // the nearest the polygon's 1 to 31 gets to the amounts of the 2D table
    {
        Gx::PolygonAttr(GX_LIGHTMASK_NONE, GX_POLYGON_MODE_MODULATE, GX_DISPLAY_MODE_FRONT,
            false, false, false, GX_DEPTH_FUNC_LESS, false, 1, 41);
        Gx::TexImageParam(0, false, false, false, false, GX_TEXSIZE_8,
            GX_TEXSIZE_8, GX_TEXFMT_NONE, false, GX_TEXGEN_NONE);
        for (int pass = 0; pass < 2; pass++)
        {
            Gx::Color(pass == 0 ? Rgb<5, 5, 5>(31, 31, 31) : Rgb<5, 5, 5>(0, 0, 0));
            const int first = pass == 0 ? 0 : 192 - SHEEN_BOTTOM_LINES;
            const int last = pass == 0 ? SHEEN_TOP_LINES : 192;
            for (int y = first; y < last; y += 4)
            {
                // 1/256 of the way to white or black, as a share of 31
                int amount = sheenAt(y + 2);
                if (amount < 0)
                    amount = -amount;
                const u32 alpha = (u32)((amount * 31 + 128) >> 8);
                if (alpha == 0)
                    continue;
                Gx::PolygonAttr(GX_LIGHTMASK_NONE, GX_POLYGON_MODE_MODULATE, GX_DISPLAY_MODE_FRONT,
                    false, false, false, GX_DEPTH_FUNC_LESS, false, alpha, 41);
                Gx::Begin(GX_PRIMITIVE_QUAD);
                vertex(0, y, 498);
                vertex(0, y + 4 > last ? last : y + 4, 498);
                vertex(256, y + 4 > last ? last : y + 4, 498);
                vertex(256, y, 498);
                Gx::End();
            }
        }
    }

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

void ModernMainBackground::Update2D()
{
    if (!Render2D::sEnabled)
    {
        Render2D::sGroundValid = false;
        return;
    }
    const auto& look = _palette->GetLook();
    const auto top = _materialColorScheme->inverseOnSurface;
    const auto bottom = look.hasColors ? look.backgroundBottom : top;
    Render2D::sGroundTop = top;
    Render2D::sGroundBottom = bottom;
    Render2D::sGroundValid = true;

    const int patternAlpha = _patternLoaded ? look.patternAlpha : 0;
    const auto patternColor = look.patternColor;
    const u32 key = ColorConverter::ToGBGR565(top) ^ (ColorConverter::ToGBGR565(bottom) << 16)
        ^ (ColorConverter::ToGBGR565(patternColor) * 0x9E3779B1u) ^ ((u32)patternAlpha << 27);
    if (_tableValid2D && key == _colorsKey2D)
        return;
    // the table the dma let go of at the last vblank
    if (_tableValid2D && Background2D::sVBlankCount == _swapVBlank2D)
        return;

    const int back = _tableValid2D ? 1 - _front2D : _front2D;
    u16* table = sLineColors2D[back][0];
    u16* alt = sLineColors2D[back][1];
    for (int y = 0; y < Background2D::kTableLines; y++)
    {
        // the 3D quad shaded from the top color at line 0 to the bottom one at 192
        const int t = y * 256 / 192;
        const auto plain = Rgb<8, 8, 8>(
            (top.r * (256 - t) + bottom.r * t) >> 8,
            (top.g * (256 - t) + bottom.g * t) >> 8,
            (top.b * (256 - t) + bottom.b * t) >> 8);
        const auto base = withSheen(plain, y);
        u16* line = &table[y * 16];
        u16* altLine = &alt[y * 16];
        line[0] = 0;
        altLine[0] = 0;
        for (int i = 1; i < 16; i++)
        {
            // color i is the pattern texels of alpha (i - 1) / 14, seen
            // through the pattern quad's own alpha
            const int amount = (i - 1) * patternAlpha * 256 / (14 * 31);
            const Rgb<8, 8, 8> mixed(
                (base.r * (256 - amount) + patternColor.r * amount) >> 8,
                (base.g * (256 - amount) + patternColor.g * amount) >> 8,
                (base.b * (256 - amount) + patternColor.b * amount) >> 8);
            line[i] = Render2D::ToPaletteDithered(mixed, 0);
            altLine[i] = Render2D::ToPaletteDithered(mixed, 1);
        }
    }
    DC_FlushRange(table, sizeof(sLineColors2D[0][0]));
    DC_FlushRange(alt, sizeof(sLineColors2D[0][1]));
    _front2D = back;
    _colorsKey2D = key;
    _tableValid2D = true;
    _swapVBlank2D = Background2D::sVBlankCount;
    if (_active2D)
    {
        Background2D::sTableAlt = alt;
        Background2D::sTable = table;
    }
}

void ModernMainBackground::Upload2DTiles()
{
    // the pattern's alpha in 15 steps as colors 1 to 15, so no pixel is see-through
    const auto& look = _palette->GetLook();
    int index = (int)look.pattern - 1;
    vu32* tiles = (vu32*)BG2D_TILES_ADDRESS;
    for (int tile = 0; tile < 16; tile++)
    {
        const int tx = (tile & 3) * 8;
        const int ty = (tile >> 2) * 8;
        for (int row = 0; row < 8; row++)
        {
            u32 word = 0;
            for (int x = 0; x < 8; x++)
            {
                u32 color = 1;
                if (_patternLoaded && index >= 0 && index < MODERN_PATTERN_COUNT)
                {
                    int alpha = sModernPatterns[index][(ty + row) * PATTERN_SIZE + tx + x] >> 3;
                    color = 1 + (alpha * 14 + 15) / 31;
                }
                word |= color << (x * 4);
            }
            tiles[tile * 8 + row] = word;
        }
    }
    vu16* map = (vu16*)BG2D_MAP_ADDRESS;
    for (int my = 0; my < 32; my++)
    {
        for (int mx = 0; mx < 32; mx++)
            map[my * 32 + mx] = (BG2D_FIRST_TILE + (my & 3) * 4 + (mx & 3)) | (BG2D_PALETTE << 12);
    }
}

void ModernMainBackground::Stop2D()
{
    Background2D::sTableAlt = nullptr;
    Background2D::sTable = nullptr;
    // back to how the browser set it up: mode 3, background 3 behind the 3D
    REG_DISPCNT = (REG_DISPCNT & ~7) | 3;
    _active2D = false;
}

void ModernMainBackground::VBlank()
{
    if (!Render2D::sEnabled)
    {
        if (_active2D)
            Stop2D();
        return;
    }
    // the backgrounds stay off while the boot page shows (background 1 tells)
    if (!(REG_DISPCNT & (1 << 9)) || !_tableValid2D)
        return;
    // the tiles and the map go up again whenever something else had the vram
    const u16 firstEntry = BG2D_FIRST_TILE | (BG2D_PALETTE << 12);
    if (!_active2D || *(vu16*)BG2D_MAP_ADDRESS != firstEntry)
        Upload2DTiles();
    if (!_active2D)
    {
        _active2D = true;
        Background2D::sTableAlt = sLineColors2D[_front2D][1];
        Background2D::sTable = sLineColors2D[_front2D][0];
    }
    REG_BG3CNT = BG_32x32 | BG_PRIORITY_3 | BG_COLOR_16 | BG_MAP_BASE(BG2D_MAP_BASE) | BG_TILE_BASE(BG2D_TILE_BASE);
    // the 3D pattern drew texel x - scroll at screen x
    REG_BG3HOFS = (u16)(-(_scrollX / (16 * 60)));
    REG_BG3VOFS = (u16)(-(_scrollY / (16 * 60)));
    // mode 0, so background 3 is a tiled one like the others, and on
    REG_DISPCNT = (REG_DISPCNT & ~7) | (1 << 11);
}

void ModernMainBackground::LoadResources(const ITheme& theme, const VramContext& vramContext)
{
    MaterialMainBackground::LoadResources(theme, vramContext);
    _patternLoaded = false;
    _tableValid2D = false;
    if (_active2D)
        Stop2D();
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
