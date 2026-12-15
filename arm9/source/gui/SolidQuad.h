#pragma once
#include "gui/Gx.h"
#include "core/math/Rgb.h"

namespace SolidQuad
{
    /// @brief Draws a flat, untextured rectangle on the 3D layer of the main screen.
    /// @param x Left edge in pixels.
    /// @param y Top edge in pixels.
    /// @param width Width in pixels.
    /// @param height Height in pixels.
    /// @param depth Depth, smaller is nearer: the backgrounds sit at 500, list
    ///        rows at 300 and 3D text at 200.
    /// @param color The color; the 3D engine keeps 5 bits per channel of it.
    /// @param alpha Polygon alpha, 0 to 31.
    /// @param polygonId Polygon id; translucent quads drawn over each other need different ones.
    static inline void Draw(int x, int y, int width, int height, int depth,
        const Rgb<8, 8, 8>& color, u32 alpha = 31, u32 polygonId = 0)
    {
        if (width <= 0 || height <= 0)
            return;
        Gx::MtxIdentity();
        Gx::PolygonAttr(GX_LIGHTMASK_NONE, GX_POLYGON_MODE_MODULATE, GX_DISPLAY_MODE_FRONT,
            false, false, false, GX_DEPTH_FUNC_LESS, false, alpha, polygonId);
        Gx::TexImageParam(0, false, false, false, false, GX_TEXSIZE_8,
            GX_TEXSIZE_8, GX_TEXFMT_NONE, false, GX_TEXGEN_NONE);
        Gx::Color(Rgb<5, 5, 5>(color));
        Gx::Begin(GX_PRIMITIVE_QUAD);
        REG_GX_VTX_16 = GX_VTX_PACK(x << 6, y << 3);
        REG_GX_VTX_16 = depth << 6;
        REG_GX_VTX_16 = GX_VTX_PACK(x << 6, (y + height) << 3);
        REG_GX_VTX_16 = depth << 6;
        REG_GX_VTX_16 = GX_VTX_PACK((x + width) << 6, (y + height) << 3);
        REG_GX_VTX_16 = depth << 6;
        REG_GX_VTX_16 = GX_VTX_PACK((x + width) << 6, y << 3);
        REG_GX_VTX_16 = depth << 6;
        Gx::End();
    }
}
