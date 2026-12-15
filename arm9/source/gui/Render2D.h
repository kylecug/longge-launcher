#pragma once
#include "core/math/Rgb.h"
#include "core/math/ColorConverter.h"

/// @brief The 2D way of drawing the browser's list and grid layouts: the
///        background on a tiled layer, the text and the sliding selection as
///        sprites, so a frame of the browser needs no 3D at all. FrameRate can
///        then run the faster screen rates, which a 3D frame cannot follow.
///        The built-in themes read this when they make their views; a custom
///        theme keeps drawing in 3D.
namespace Render2D
{
    /// @brief Whether the list and grid layouts draw in 2D (a display setting).
    inline bool sEnabled = false;

    /// @brief The colors at the top and the bottom of the 2D background, set by
    ///        the background each frame, so sprites can blend their edges into
    ///        what is under them.
    inline Rgb<8, 8, 8> sGroundTop;
    inline Rgb<8, 8, 8> sGroundBottom;
    inline bool sGroundValid = false;

    /// @brief The background's color at a screen line, or \p fallback when no
    ///        2D background set one.
    static inline Rgb<8, 8, 8> GroundAt(int y, const Rgb<8, 8, 8>& fallback)
    {
        if (!sGroundValid)
            return fallback;
        if (y < 0)
            y = 0;
        else if (y > 191)
            y = 191;
        return Rgb<8, 8, 8>(
            (sGroundTop.r * (191 - y) + sGroundBottom.r * y) / 191,
            (sGroundTop.g * (191 - y) + sGroundBottom.g * y) / 191,
            (sGroundTop.b * (191 - y) + sGroundBottom.b * y) / 191);
    }

    /// @brief Packs a color for a 2D palette the way a 3D vertex color is
    ///        rounded, so a 2D layout shows the very same shade as the 3D one.
    static inline u16 ToPalette(const Rgb<8, 8, 8>& color)
    {
        return ColorConverter::ToXBGR555(Rgb<5, 5, 5>(color));
    }
}
