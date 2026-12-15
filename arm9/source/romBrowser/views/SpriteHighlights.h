#pragma once
#include <memory>
#include "gui/views/SelectionHighlight.h"
#include "core/math/Rgb.h"
#include "themes/material/MaterialColorScheme.h"
#include "DenseListItemView.h"

/// @brief A rounded selection shape drawn with sprites instead of 3D, for the
///        2D way of drawing the lists (see Render2D). The shape is drawn into
///        tiles once for its size and style, and only its 16 colors change
///        from frame to frame, so the accent can follow the icon and the shape
///        can fade without drawing it again. It is cut in pieces 64 px wide,
///        each with colors of its own, so a gradient runs across the whole bar.
class SpriteShapeHighlight : public ISelectionHighlight
{
public:
    void InitVram(const VramContext& vramContext) override;
    void VBlank() override;

    /// @brief A rounded rectangle in canvas pixels; w 0 for none.
    struct Shape
    {
        int x = 0, y = 0, w = 0, h = 0, r = 0;
    };

    /// @brief Where the parts of the shape are, in the canvas.
    struct Geometry
    {
        int canvasWidth = 0;
        int canvasHeight = 0;
        /// @brief A soft see-through ring around everything.
        Shape halo;
        /// @brief The shape itself; its rim when there is an inner shape.
        Shape outer;
        /// @brief The body inside the rim.
        Shape inner;
        /// @brief A small bar over the body, at its left.
        Shape pill;
    };

    /// @brief The colors of the parts; the rim and the body run left to right.
    struct Colors
    {
        Rgb<8, 8, 8> ground;
        Rgb<8, 8, 8> halo;
        u32 haloAlpha256 = 0;
        Rgb<8, 8, 8> rimLeft, rimRight;
        Rgb<8, 8, 8> bodyLeft, bodyRight;
        Rgb<8, 8, 8> pill;
    };

protected:
    SpriteShapeHighlight(int maxPieces, int maxPieceHeight);

    /// @brief Draws the shape with its canvas at \p x, \p y.
    /// @param key Anything that changes the geometry; a new key draws the tiles again.
    void DrawShape(GraphicsContext& graphicsContext, int x, int y, u32 key, const Geometry& geometry,
        const Colors& colors, int visibility);

private:
    int _maxPieces;
    int _maxPieceHeight;
    std::unique_ptr<u32[]> _canvas;
    u32 _canvasBytes;
    u32 _key = 0xFFFFFFFF;
    Geometry _geometry;
    int _pieceCount = 0;
    int _pieceHeight = 0;
    u32 _vramOffset = 0;
    vu16* _vramAddress = nullptr;
    volatile bool _dirty = false;
    bool _uploaded = false;

    void Rasterize(const Geometry& geometry);
    void PieceColors(int piece, const Colors& colors, int visibility, u16* dst) const;
};

/// @brief DenseListHighlight in sprites: the same styles, colors and corners.
class DenseListSpriteHighlight : public SpriteShapeHighlight
{
public:
    explicit DenseListSpriteHighlight(const MaterialColorScheme* scheme)
        : SpriteShapeHighlight(4, 64), _scheme(scheme) { }

    void SetStyle(DenseListItemView::FocusStyle style) { _style = style; }
    void SetCornerPercent(int percent) { _cornerPercent = percent; }

    void Draw(GraphicsContext& graphicsContext, const Rectangle& bounds, int visibility) override;

private:
    const MaterialColorScheme* _scheme;
    DenseListItemView::FocusStyle _style = DenseListItemView::FocusStyle::Stripe;
    int _cornerPercent = 100;
};

/// @brief IconGridHighlight in sprites: the accent frame and its glow.
class IconGridSpriteHighlight : public SpriteShapeHighlight
{
public:
    explicit IconGridSpriteHighlight(const MaterialColorScheme* scheme)
        : SpriteShapeHighlight(1, 64), _scheme(scheme) { }

    void SetCornerPercent(int percent) { _cornerPercent = percent; }

    void Draw(GraphicsContext& graphicsContext, const Rectangle& bounds, int visibility) override;

private:
    const MaterialColorScheme* _scheme;
    int _cornerPercent = 100;
};
