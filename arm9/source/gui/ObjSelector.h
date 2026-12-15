#pragma once
#include <algorithm>
#include "gui/GraphicsContext.h"
#include "gui/OamBuilder.h"
#include "gui/PaletteManager.h"
#include "gui/palette/DirectPalette.h"
#include "gui/views/SelectionHighlight.h"
#include "core/math/ColorConverter.h"
#include "gui/RoundedQuad.h"
#include "themes/material/MaterialColorScheme.h"

/// @brief The rounded selection bar of the sheets and the cheats and recents
///        lists, drawn with sprites: a left cap, a right cap and flat pieces
///        between them (see tools/gen_selector.py for the art, which lives in
///        cheatSelector.png). It is tinted with the accent and has smooth,
///        antialiased corners and a faint sheen along its top.
namespace ObjSelector
{
    static constexpr int kHeight = 24;
    static constexpr u32 kLeftOffset = 0;
    static constexpr u32 kRightOffset = 256;
    static constexpr u32 kFlatOffset = 512;

    /// @brief The color of the bar itself, which text over it blends into.
    static inline Rgb<8, 8, 8> BodyColor(const MaterialColorScheme& scheme, const Rgb<8, 8, 8>& surface)
    {
        auto tinted = RoundedQuad::Mix(surface, scheme.primary, 46);
        return RoundedQuad::Mix(tinted, scheme.onSurface, 18);
    }

    /// @brief Draws the bar.
    /// @param vramOffset Where the art was loaded in sprite vram.
    /// @param visibility 0 (gone) to 256; it fades into \p surface.
    static inline void Draw(GraphicsContext& graphicsContext, u32 vramOffset, int x, int y, int width,
        int visibility, const MaterialColorScheme& scheme, const Rgb<8, 8, 8>& surface)
    {
        if (visibility <= 0 || width < 32 || !graphicsContext.IsVisible(Rectangle(x, y, width, kHeight)))
            return;
        auto body = RoundedQuad::Mix(surface, BodyColor(scheme, surface), visibility);
        auto sheen = RoundedQuad::Mix(body, Rgb<8, 8, 8>(255, 255, 255), 20 * visibility >> 8);
        u16 colors[16];
        colors[0] = 0;
        for (int i = 1; i <= 6; i++)
            colors[i] = ColorConverter::ToGBGR565(RoundedQuad::Mix(surface, body, i * 256 / 7));
        colors[7] = ColorConverter::ToGBGR565(body);
        colors[8] = ColorConverter::ToGBGR565(sheen);
        for (int i = 9; i < 16; i++)
            colors[i] = colors[7];
        u32 row = graphicsContext.GetPaletteManager().AllocRow(DirectPalette(colors), y, y + kHeight);

        const int flatStart = x + 16;
        const int flatEnd = x + width - 16;
        const int flatCount = std::max(0, (flatEnd - flatStart + 31) / 32);
        auto oams = graphicsContext.GetOamManager().AllocOams(2 + flatCount);
        const u32 priority = graphicsContext.GetPriority();
        OamBuilder::OamWithSize<16, 32>(x, y, (vramOffset + kLeftOffset) >> 7)
            .WithPalette16(row).WithPriority(priority).Build(oams[0]);
        OamBuilder::OamWithSize<16, 32>(flatEnd, y, (vramOffset + kRightOffset) >> 7)
            .WithPalette16(row).WithPriority(priority).Build(oams[1]);
        for (int i = 0; i < flatCount; i++)
        {
            // the last piece is pulled back so it ends at the right cap
            int fx = std::min(flatStart + i * 32, flatEnd - 32);
            OamBuilder::OamWithSize<32, 32>(fx, y, (vramOffset + kFlatOffset) >> 7)
                .WithPalette16(row).WithPriority(priority).Build(oams[2 + i]);
        }
    }

    /// @brief Turns how much of a slot a sliding bar covers into a focus amount, 0 to 256.
    static inline int Overlap(int barX, int barY, int barWidth, const Rectangle& slot)
    {
        int ox = std::min(barX + barWidth, slot.GetRight()) - std::max(barX, slot.GetLeft());
        int oy = std::min(barY + kHeight, slot.GetY() + slot.GetHeight()) - std::max(barY, slot.GetY());
        if (ox <= 0 || oy <= 0 || slot.GetWidth() <= 0)
            return 0;
        return std::min(256, (ox * oy * 256) / (slot.GetWidth() * kHeight));
    }
}

/// @brief The rounded bar as the sliding selection of a recycler list.
class ObjSelectorHighlight : public ISelectionHighlight
{
public:
    ObjSelectorHighlight(const MaterialColorScheme* scheme, u32 vramOffset)
        : _scheme(scheme), _vramOffset(vramOffset) { }

    void Draw(GraphicsContext& graphicsContext, const Rectangle& bounds, int visibility) override
    {
        ObjSelector::Draw(graphicsContext, _vramOffset, bounds.GetX(), bounds.GetY(), bounds.GetWidth(),
            visibility, *_scheme, _scheme->GetColor(md::sys::color::surfaceContainerLow));
    }

private:
    const MaterialColorScheme* _scheme;
    u32 _vramOffset;
};
