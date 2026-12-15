#pragma once
#include "gui/Gx.h"
#include "core/math/Rgb.h"

/// @brief Rounded rectangles on the 3D layer of the main screen, filled with a
///        left to right gradient. The corners are triangle fans with
///        sub-pixel vertices, so the engine's edge antialiasing smooths them.
namespace RoundedQuad
{
    struct Fill
    {
        Rgb<8, 8, 8> left;
        Rgb<8, 8, 8> right;
        /// @brief The gradient runs over [x0, x0 + width) in 1/64 px.
        int x0;
        int width;

        Rgb<5, 5, 5> At(int x64) const
        {
            if (width <= 0)
                return Rgb<5, 5, 5>(left);
            int t = ((x64 - x0) * 256) / width;
            t = t < 0 ? 0 : (t > 256 ? 256 : t);
            return Rgb<5, 5, 5>(Rgb<8, 8, 8>(
                (left.r * (256 - t) + right.r * t) >> 8,
                (left.g * (256 - t) + right.g * t) >> 8,
                (left.b * (256 - t) + right.b * t) >> 8));
        }
    };

    static inline void Vertex(const Fill& fill, int x64, int y64, int depth)
    {
        Gx::Color(fill.At(x64));
        REG_GX_VTX_16 = GX_VTX_PACK(x64, y64 >> 3);
        REG_GX_VTX_16 = depth << 6;
    }

    static inline void Rect(const Fill& fill, int x0, int y0, int x1, int y1, int depth)
    {
        if (x1 <= x0 || y1 <= y0)
            return;
        Vertex(fill, x0, y0, depth);
        Vertex(fill, x0, y1, depth);
        Vertex(fill, x1, y1, depth);
        Vertex(fill, x1, y0, depth);
    }

    /// @brief Draws a rounded rectangle.
    /// @param x, y, width, height The rectangle in pixels.
    /// @param radius Corner radius in pixels; at most half the shorter side.
    /// @param depth Depth, smaller is nearer (backgrounds 500, rows 300, text 200).
    /// @param left Color at the left edge.
    /// @param right Color at the right edge.
    /// @param alpha Polygon alpha, 1 to 31 (0 would draw a wireframe).
    /// @param polygonId Polygon id; translucent shapes over each other need different ones.
    static inline void Draw(int x, int y, int width, int height, int radius, int depth,
        const Rgb<8, 8, 8>& left, const Rgb<8, 8, 8>& right, u32 alpha = 31, u32 polygonId = 0)
    {
        if (width <= 0 || height <= 0 || alpha == 0)
            return;
        int maxRadius = (width < height ? width : height) / 2;
        if (radius > maxRadius)
            radius = maxRadius;

        const int x0 = x << 6, y0 = y << 6, x1 = (x + width) << 6, y1 = (y + height) << 6;
        const int r = radius << 6;
        const Fill fill { left, right, x0, x1 - x0 };

        Gx::MtxIdentity();
        Gx::PolygonAttr(GX_LIGHTMASK_NONE, GX_POLYGON_MODE_MODULATE, GX_DISPLAY_MODE_BOTH,
            false, false, false, GX_DEPTH_FUNC_LESS, false, alpha, polygonId);
        Gx::TexImageParam(0, false, false, false, false, GX_TEXSIZE_8,
            GX_TEXSIZE_8, GX_TEXFMT_NONE, false, GX_TEXGEN_NONE);

        Gx::Begin(GX_PRIMITIVE_QUAD);
        Rect(fill, x0 + r, y0, x1 - r, y1, depth);     // middle, full height
        Rect(fill, x0, y0 + r, x0 + r, y1 - r, depth); // left band
        Rect(fill, x1 - r, y0 + r, x1, y1 - r, depth); // right band
        Gx::End();

        if (r <= 0)
            return;

        // cos of 0, 22.5, 45, 67.5 and 90 degrees in 1/256
        static constexpr int kCos[5] = { 256, 237, 181, 98, 0 };
        const int centers[4][2] =
        {
            { x0 + r, y0 + r }, { x1 - r, y0 + r }, { x1 - r, y1 - r }, { x0 + r, y1 - r }
        };
        const int signs[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
        Gx::Begin(GX_PRIMITIVE_TRIANGLE);
        for (int c = 0; c < 4; c++)
        {
            int cx = centers[c][0], cy = centers[c][1];
            for (int i = 0; i < 4; i++)
            {
                int ax = cx + signs[c][0] * ((r * kCos[i]) >> 8);
                int ay = cy + signs[c][1] * ((r * kCos[4 - i]) >> 8);
                int bx = cx + signs[c][0] * ((r * kCos[i + 1]) >> 8);
                int by = cy + signs[c][1] * ((r * kCos[3 - i]) >> 8);
                Vertex(fill, cx, cy, depth);
                Vertex(fill, ax, ay, depth);
                Vertex(fill, bx, by, depth);
            }
        }
        Gx::End();
    }

    static inline Rgb<8, 8, 8> Mix(const Rgb<8, 8, 8>& a, const Rgb<8, 8, 8>& b, int t256)
    {
        return Rgb<8, 8, 8>(
            (a.r * (256 - t256) + b.r * t256) >> 8,
            (a.g * (256 - t256) + b.g * t256) >> 8,
            (a.b * (256 - t256) + b.b * t256) >> 8);
    }
}
