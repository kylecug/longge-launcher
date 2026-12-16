#pragma once
#include "gui/views/SelectionHighlight.h"
#include "gui/RoundedQuad.h"
#include "CornerRadius.h"
#include "themes/material/MaterialColorScheme.h"
#include "DenseListItemView.h"

#define HIGHLIGHT_DEPTH 300

/// @brief The sliding selection of the dense, compact and banner lists: a
///        rounded bar with a soft accent gradient and an accent pill at its left.
class DenseListHighlight : public ISelectionHighlight
{
public:
    explicit DenseListHighlight(const MaterialColorScheme* scheme)
        : _scheme(scheme) { }

    void SetStyle(DenseListItemView::FocusStyle style) { _style = style; }
    void SetCornerPercent(int percent) { _cornerPercent = percent; }

    void Draw(GraphicsContext& graphicsContext, const Rectangle& bounds, int visibility) override
    {
        const auto& scheme = *_scheme;
        const int x = bounds.GetX();
        const int y = bounds.GetY();
        const int w = bounds.GetWidth();
        const int h = bounds.GetHeight();
        const int radius = DenseCornerRadius(h, _cornerPercent);
        // fully shown it is opaque; while it fades it turns see-through, with
        // ids of its own so its parts still stack over each other
        const bool fading = visibility < 256;
        const u32 alpha = fading ? std::max(1, visibility * 31 / 256) : 31;
        const u32 bodyId = fading ? 4 : 0;
        const u32 pillId = fading ? 5 : 0;

        const auto bodyLeft = RoundedQuad::Mix(scheme.mainIconBg, scheme.primary, 72);
        const auto bodyRight = scheme.mainIconBg;
        const int pillHeight = std::max(6, h / 2);
        const int pillY = y + (h - pillHeight) / 2;

        switch (_style)
        {
            case DenseListItemView::FocusStyle::Ring:
            {
                RoundedQuad::Draw(x, y, w, h, radius, HIGHLIGHT_DEPTH + 1,
                    scheme.primary, RoundedQuad::Mix(scheme.primary, scheme.mainIconBg, 96), alpha, pillId);
                RoundedQuad::Draw(x + 2, y + 2, w - 4, h - 4, radius - 2, HIGHLIGHT_DEPTH,
                    bodyLeft, bodyRight, alpha, bodyId);
                break;
            }
            case DenseListItemView::FocusStyle::Glow:
            {
                // halo, then a bright rim, then the dark body inside it
                RoundedQuad::Draw(x - 2, y - 2, w + 4, h + 4, radius + 2, HIGHLIGHT_DEPTH + 2,
                    scheme.primary, scheme.primary, std::max<u32>(1, 9 * visibility / 256), 6);
                RoundedQuad::Draw(x, y, w, h, radius, HIGHLIGHT_DEPTH + 1,
                    scheme.primary, RoundedQuad::Mix(scheme.primary, scheme.inverseOnSurface, 140), alpha, pillId);
                RoundedQuad::Draw(x + 1, y + 1, w - 2, h - 2, std::max(0, radius - 1), HIGHLIGHT_DEPTH,
                    RoundedQuad::Mix(scheme.inverseOnSurface, scheme.primary, 40), scheme.inverseOnSurface,
                    alpha, bodyId);
                break;
            }
            case DenseListItemView::FocusStyle::Outline:
            {
                RoundedQuad::Draw(x, y, w, h, radius, HIGHLIGHT_DEPTH + 1,
                    scheme.primary, scheme.primary, alpha, pillId);
                RoundedQuad::Draw(x + 1, y + 1, w - 2, h - 2, std::max(0, radius - 1), HIGHLIGHT_DEPTH,
                    scheme.inverseOnSurface, scheme.inverseOnSurface, alpha, bodyId);
                break;
            }
            case DenseListItemView::FocusStyle::Block:
            {
                RoundedQuad::Draw(x, y, w, h, radius, HIGHLIGHT_DEPTH,
                    scheme.primary, RoundedQuad::Mix(scheme.primary, scheme.mainIconBg, 60), alpha, bodyId);
                break;
            }
            case DenseListItemView::FocusStyle::Translucent:
            {
                // over a theme's own picture: tinted glass, the text keeps the
                // theme's color; id 2 so the text drawn over it still shows
                RoundedQuad::Draw(x, y, w, h, radius, HIGHLIGHT_DEPTH, scheme.primary,
                    RoundedQuad::Mix(scheme.primary, scheme.mainIconBg, 128),
                    std::max<u32>(1, 13 * visibility / 256), 2);
                RoundedQuad::Draw(x + 2, pillY, 3, pillHeight, 1, HIGHLIGHT_DEPTH - 1,
                    scheme.primary, scheme.primary, alpha, pillId);
                break;
            }
            default:
            {
                RoundedQuad::Draw(x, y, w, h, radius, HIGHLIGHT_DEPTH, bodyLeft, bodyRight, alpha, bodyId);
                RoundedQuad::Draw(x + 2, pillY, 3, pillHeight, 1, HIGHLIGHT_DEPTH - 1,
                    scheme.primary, scheme.primary, alpha, pillId);
                break;
            }
        }
    }

private:
    const MaterialColorScheme* _scheme;
    DenseListItemView::FocusStyle _style = DenseListItemView::FocusStyle::Stripe;
    int _cornerPercent = 100;
};

/// @brief The sliding selection of the icon grids: an accent frame and a soft
///        glow behind the cell, showing around its edge.
class IconGridHighlight : public ISelectionHighlight
{
public:
    explicit IconGridHighlight(const MaterialColorScheme* scheme)
        : _scheme(scheme) { }

    void SetCornerPercent(int percent) { _cornerPercent = percent; }

    void Draw(GraphicsContext& graphicsContext, const Rectangle& bounds, int visibility) override
    {
        const auto& scheme = *_scheme;
        const int x = bounds.GetX();
        const int y = bounds.GetY();
        const bool fading = visibility < 256;
        const u32 alpha = fading ? std::max(1, visibility * 31 / 256) : 31;
        // the cell art covers about x - 1 to x + 45; a frame 3 px past it
        RoundedQuad::Draw(x - 4, y - 4, 52, 52, GridCornerRadius(_cornerPercent), HIGHLIGHT_DEPTH,
            scheme.primary, RoundedQuad::Mix(scheme.primary, scheme.mainIconBg, 110),
            alpha, fading ? 4 : 0);
        RoundedQuad::Draw(x - 7, y - 7, 58, 58, 3 + GridCornerRadius(_cornerPercent), HIGHLIGHT_DEPTH + 1,
            scheme.primary, scheme.primary, std::max<u32>(1, 7 * visibility / 256), 6);
    }

private:
    const MaterialColorScheme* _scheme;
    int _cornerPercent = 100;
};
