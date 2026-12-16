#include "common.h"
#include <algorithm>
#include <string.h>
#include "gui/GraphicsContext.h"
#include "gui/OamBuilder.h"
#include "gui/PaletteManager.h"
#include "gui/palette/DirectPalette.h"
#include "gui/VramContext.h"
#include "gui/IVramManager.h"
#include "gui/RoundedQuad.h"
#include "CornerRadius.h"
#include "gui/Render2D.h"
#include "core/math/ColorConverter.h"
#include "SpriteHighlights.h"

// What each of the 16 colors of a piece stands for. The tiles say which part
// of the shape a pixel is, and the colors say what that part looks like now.
#define IDX_HALO            1   // the see-through halo
#define IDX_HALO_EDGE       2   // the halo's antialiased corners, half way
#define IDX_EDGE_THIRD      3   // the shape's outer edge, a third over what is under it
#define IDX_EDGE_TWO_THIRDS 4   // and two thirds
#define IDX_RIM             5   // the rim, two bands across the piece (5 and 6)
#define IDX_RIM_TO_BODY     7   // where the rim meets the body, half way
#define IDX_BODY            8   // the body, six bands across the piece (8 to 13)
#define IDX_PILL            14
#define IDX_PILL_EDGE       15  // the pill's edge, half way over the body

#define PIECE_WIDTH         64
#define RIM_BANDS           2
#define BODY_BANDS          6

SpriteShapeHighlight::SpriteShapeHighlight(int maxPieces, int maxPieceHeight)
    : _maxPieces(maxPieces), _maxPieceHeight(maxPieceHeight)
{
    _canvasBytes = maxPieces * PIECE_WIDTH * maxPieceHeight / 2;
    _canvas = std::make_unique<u32[]>(_canvasBytes / 4);
}

void SpriteShapeHighlight::InitVram(const VramContext& vramContext)
{
    const auto objVramManager = vramContext.GetObjVramManager();
    if (!objVramManager)
        return;
    _vramOffset = objVramManager->Alloc(_canvasBytes);
    _vramAddress = objVramManager->GetVramAddress(_vramOffset);
    // the vram is new: the tiles have to go up again
    _uploaded = false;
    if (_key != 0xFFFFFFFF)
        _dirty = true;
}

void SpriteShapeHighlight::VBlank()
{
    if (!_dirty || !_vramAddress)
        return;
    // words, since vram takes no single bytes
    const u32 words = _pieceCount * PIECE_WIDTH * _pieceHeight / 8;
    vu32* dst = (vu32*)_vramAddress;
    const u32* src = _canvas.get();
    for (u32 i = 0; i < words; i++)
        dst[i] = src[i];
    _dirty = false;
    _uploaded = true;
}

/// @brief How much of a pixel a rounded rectangle covers, 0 to 16.
static int coverage(const SpriteShapeHighlight::Shape& shape, int px, int py)
{
    if (shape.w <= 0 || shape.h <= 0)
        return 0;
    if (px < shape.x || py < shape.y || px >= shape.x + shape.w || py >= shape.y + shape.h)
        return 0;
    const int r = std::min(shape.r, std::min(shape.w, shape.h) / 2);
    int cx, cy;
    if (px < shape.x + r)
        cx = shape.x + r;
    else if (px >= shape.x + shape.w - r)
        cx = shape.x + shape.w - r;
    else
        return 16;
    if (py < shape.y + r)
        cy = shape.y + r;
    else if (py >= shape.y + shape.h - r)
        cy = shape.y + shape.h - r;
    else
        return 16;
    // a corner: 4 by 4 samples, in eighths of a pixel
    const int r8 = r * 8;
    const int limit = r8 * r8;
    int count = 0;
    for (int sy = 0; sy < 4; sy++)
    {
        int dy = py * 8 + sy * 2 + 1 - cy * 8;
        for (int sx = 0; sx < 4; sx++)
        {
            int dx = px * 8 + sx * 2 + 1 - cx * 8;
            if (dx * dx + dy * dy <= limit)
                count++;
        }
    }
    return count;
}

void SpriteShapeHighlight::Rasterize(const Geometry& geometry)
{
    _geometry = geometry;
    _pieceCount = std::min(_maxPieces, (geometry.canvasWidth + PIECE_WIDTH - 1) / PIECE_WIDTH);
    _pieceHeight = geometry.canvasHeight <= 32 ? 32 : _maxPieceHeight;
    const int pieceBytes = PIECE_WIDTH * _pieceHeight / 2;
    u8* canvas = (u8*)_canvas.get();
    memset(canvas, 0, _canvasBytes);
    const bool hasInner = geometry.inner.w > 0;
    const int height = std::min(geometry.canvasHeight, _pieceHeight);
    const int width = std::min(geometry.canvasWidth, _pieceCount * PIECE_WIDTH);
    for (int y = 0; y < height; y++)
    {
        for (int x = 0; x < width; x++)
        {
            const int lx = x % PIECE_WIDTH;
            int index = 0;
            const int pill = coverage(geometry.pill, x, y);
            const int inner = hasInner ? coverage(geometry.inner, x, y) : 0;
            const int outer = coverage(geometry.outer, x, y);
            if (pill >= 8)
                index = IDX_PILL;
            else if (pill >= 3)
                index = IDX_PILL_EDGE;
            else if (hasInner && inner >= 14)
                index = IDX_BODY + lx * BODY_BANDS / PIECE_WIDTH;
            else if (hasInner && inner >= 3)
                index = IDX_RIM_TO_BODY;
            else if (outer >= 14)
                index = hasInner ? IDX_RIM + lx * RIM_BANDS / PIECE_WIDTH : IDX_BODY + lx * BODY_BANDS / PIECE_WIDTH;
            else if (outer >= 9)
                index = IDX_EDGE_TWO_THIRDS;
            else if (outer >= 2)
                index = IDX_EDGE_THIRD;
            else
            {
                const int halo = coverage(geometry.halo, x, y);
                if (halo >= 10)
                    index = IDX_HALO;
                else if (halo >= 3)
                    index = IDX_HALO_EDGE;
            }
            if (index == 0)
                continue;
            // 1D sprite tiles: the pieces one after the other, 8 x 8 tiles
            // row by row in each, 4 bits a pixel with the left one low
            const int piece = x / PIECE_WIDTH;
            const int tile = (y >> 3) * (PIECE_WIDTH / 8) + (lx >> 3);
            u8& byte = canvas[piece * pieceBytes + tile * 32 + (y & 7) * 4 + ((lx & 7) >> 1)];
            byte |= (lx & 1) ? (index << 4) : index;
        }
    }
    _dirty = true;
}

static inline Rgb<8, 8, 8> mix(const Rgb<8, 8, 8>& a, const Rgb<8, 8, 8>& b, int t256)
{
    return RoundedQuad::Mix(a, b, std::clamp(t256, 0, 256));
}

void SpriteShapeHighlight::PieceColors(int piece, const Colors& colors, int visibility, u16* dst) const
{
    const auto& outer = _geometry.outer;
    const bool hasInner = _geometry.inner.w > 0;
    const int pieceX = piece * PIECE_WIDTH;
    auto across = [&] (int x)
    {
        return outer.w > 0 ? std::clamp((x - outer.x) * 256 / outer.w, 0, 256) : 0;
    };
    Rgb<8, 8, 8> c[16];
    const auto halo = mix(colors.ground, colors.halo, colors.haloAlpha256);
    c[IDX_HALO] = halo;
    c[IDX_HALO_EDGE] = mix(colors.ground, halo, 128);
    const int middle = across(pieceX + PIECE_WIDTH / 2);
    const auto rimMiddle = mix(colors.rimLeft, colors.rimRight, middle);
    const auto bodyMiddle = mix(colors.bodyLeft, colors.bodyRight, middle);
    const auto edgeColor = hasInner ? rimMiddle : bodyMiddle;
    const auto under = _geometry.halo.w > 0 ? halo : colors.ground;
    c[IDX_EDGE_THIRD] = mix(under, edgeColor, 85);
    c[IDX_EDGE_TWO_THIRDS] = mix(under, edgeColor, 171);
    for (int i = 0; i < RIM_BANDS; i++)
    {
        int x = pieceX + (2 * i + 1) * PIECE_WIDTH / (2 * RIM_BANDS);
        c[IDX_RIM + i] = mix(colors.rimLeft, colors.rimRight, across(x));
    }
    c[IDX_RIM_TO_BODY] = mix(rimMiddle, bodyMiddle, 128);
    for (int i = 0; i < BODY_BANDS; i++)
    {
        int x = pieceX + (2 * i + 1) * PIECE_WIDTH / (2 * BODY_BANDS);
        c[IDX_BODY + i] = mix(colors.bodyLeft, colors.bodyRight, across(x));
    }
    c[IDX_PILL] = colors.pill;
    c[IDX_PILL_EDGE] = mix(bodyMiddle, colors.pill, 128);

    dst[0] = 0;
    for (int i = 1; i < 16; i++)
    {
        // fading: everything sinks into what is under it
        auto color = visibility >= 256 ? c[i] : mix(colors.ground, c[i], visibility);
        dst[i] = Render2D::ToPalette(color);
    }
}

void SpriteShapeHighlight::DrawShape(GraphicsContext& graphicsContext, int x, int y, u32 key,
    const Geometry& geometry, const Colors& colors, int visibility)
{
    if (key != _key)
    {
        _key = key;
        _uploaded = false;
        Rasterize(geometry);
    }
    if (!_uploaded || !_vramAddress || visibility <= 0)
        return;
    if (!graphicsContext.IsVisible(Rectangle(x, y, geometry.canvasWidth, geometry.canvasHeight)))
        return;

    const int pieceBytes = PIECE_WIDTH * _pieceHeight / 2;
    const u32 priority = graphicsContext.GetPriority();
    auto oams = graphicsContext.GetOamManager().AllocOams(_pieceCount);
    for (int i = 0; i < _pieceCount; i++)
    {
        u16 palette[16];
        PieceColors(i, colors, visibility, palette);
        u32 row = graphicsContext.GetPaletteManager().AllocRow(DirectPalette(palette), y, y + _pieceHeight);
        const u32 tileOffset = (_vramOffset + i * pieceBytes) >> 7;
        if (_pieceHeight == 32)
        {
            OamBuilder::OamWithSize<64, 32>(x + i * PIECE_WIDTH, y, tileOffset)
                .WithPalette16(row).WithPriority(priority).Build(oams[i]);
        }
        else
        {
            OamBuilder::OamWithSize<64, 64>(x + i * PIECE_WIDTH, y, tileOffset)
                .WithPalette16(row).WithPriority(priority).Build(oams[i]);
        }
    }
}

void DenseListSpriteHighlight::Draw(GraphicsContext& graphicsContext, const Rectangle& bounds, int visibility)
{
    const auto& scheme = *_scheme;
    const int w = bounds.GetWidth();
    const int h = bounds.GetHeight();
    const int radius = DenseCornerRadius(h, _cornerPercent);

    // the canvas reaches 2 px past the row on every side, for the glow
    Geometry geometry;
    geometry.canvasWidth = w + 4;
    geometry.canvasHeight = h + 4;
    geometry.outer = { 2, 2, w, h, radius };

    Colors colors;
    colors.ground = Render2D::GroundAt(bounds.GetY() + h / 2, scheme.inverseOnSurface);
    colors.halo = scheme.primary;
    colors.pill = scheme.primary;
    const auto bodyLeft = RoundedQuad::Mix(scheme.mainIconBg, scheme.primary, 72);
    const auto bodyRight = scheme.mainIconBg;
    colors.bodyLeft = bodyLeft;
    colors.bodyRight = bodyRight;
    colors.rimLeft = scheme.primary;
    colors.rimRight = scheme.primary;
    const int pillHeight = std::max(6, h / 2);

    switch (_style)
    {
        case DenseListItemView::FocusStyle::Ring:
        {
            colors.rimRight = RoundedQuad::Mix(scheme.primary, scheme.mainIconBg, 96);
            geometry.inner = { 4, 4, w - 4, h - 4, std::max(0, radius - 2) };
            break;
        }
        case DenseListItemView::FocusStyle::Glow:
        {
            geometry.halo = { 0, 0, w + 4, h + 4, radius + 2 };
            colors.haloAlpha256 = 9 * 256 / 31;
            colors.rimRight = RoundedQuad::Mix(scheme.primary, scheme.inverseOnSurface, 140);
            geometry.inner = { 3, 3, w - 2, h - 2, std::max(0, radius - 1) };
            colors.bodyLeft = RoundedQuad::Mix(scheme.inverseOnSurface, scheme.primary, 40);
            colors.bodyRight = scheme.inverseOnSurface;
            break;
        }
        case DenseListItemView::FocusStyle::Outline:
        {
            geometry.inner = { 3, 3, w - 2, h - 2, std::max(0, radius - 1) };
            colors.bodyLeft = scheme.inverseOnSurface;
            colors.bodyRight = scheme.inverseOnSurface;
            break;
        }
        case DenseListItemView::FocusStyle::Block:
        {
            colors.bodyLeft = scheme.primary;
            colors.bodyRight = RoundedQuad::Mix(scheme.primary, scheme.mainIconBg, 60);
            break;
        }
        default:
        {
            // the stripe: the bar with the accent pill at its left
            geometry.pill = { 4, 2 + (h - pillHeight) / 2, 3, pillHeight, 1 };
            break;
        }
    }

    const u32 key = (w & 0x3FF) | ((h & 0xFF) << 10) | ((u32)_style << 18) | ((u32)(_cornerPercent & 0xFF) << 22);
    DrawShape(graphicsContext, bounds.GetX() - 2, bounds.GetY() - 2, key, geometry, colors, visibility);
}

void IconGridSpriteHighlight::Draw(GraphicsContext& graphicsContext, const Rectangle& bounds, int visibility)
{
    const auto& scheme = *_scheme;
    const int radius = GridCornerRadius(_cornerPercent);

    // the frame is 52 px about the cell's middle, its glow 58; the list makes
    // the bounds a little bigger as the frame lands, about the same middle
    Geometry geometry;
    geometry.canvasWidth = 64;
    geometry.canvasHeight = 64;
    geometry.halo = { 3, 3, 58, 58, 3 + radius };
    geometry.outer = { 6, 6, 52, 52, radius };

    Colors colors;
    const int middleX = bounds.GetX() + bounds.GetWidth() / 2;
    const int middleY = bounds.GetY() + bounds.GetHeight() / 2;
    colors.ground = Render2D::GroundAt(middleY, scheme.inverseOnSurface);
    colors.halo = scheme.primary;
    colors.haloAlpha256 = 7 * 256 / 31;
    colors.bodyLeft = scheme.primary;
    colors.bodyRight = RoundedQuad::Mix(scheme.primary, scheme.mainIconBg, 110);
    colors.rimLeft = colors.bodyLeft;
    colors.rimRight = colors.bodyRight;
    colors.pill = scheme.primary;

    DrawShape(graphicsContext, middleX - 32, middleY - 32, (u32)(_cornerPercent & 0xFF), geometry, colors, visibility);
}
