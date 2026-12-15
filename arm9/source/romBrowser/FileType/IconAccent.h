#pragma once
#include "core/math/Rgb.h"

/// @brief Picks the color that best stands for a 32x32 4 bpp icon, for the
///        modern themes' accent: the palette entry that covers the most pixels,
///        weighted toward saturated, not too dark colors, then lifted so it
///        reads as an accent on both a dark and a light background.
namespace IconAccent
{
    /// @param gfx The 512 bytes of the icon's tiles.
    /// @param pltt The icon's 16 BGR555 colors; entry 0 is transparent.
    /// @param result The accent, when one was found.
    /// @return \c false for an icon that is grey or empty, which has no accent.
    bool FromIcon4bpp(const u8* gfx, const u16* pltt, Rgb<8, 8, 8>& result);
}
