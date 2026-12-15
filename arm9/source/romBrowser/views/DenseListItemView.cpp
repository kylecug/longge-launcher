#include "common.h"
#include "gui/GraphicsContext.h"
#include "gui/SolidQuad.h"
#include "gui/RoundedQuad.h"
#include "gui/OamScaler.h"
#include "gui/views/Label3DView.h"
#include "gui/views/Label2DView.h"
#include "gui/Render2D.h"
#include "themes/material/MaterialColorScheme.h"
#include "themes/IFontRepository.h"
#include "DenseListItemView.h"

#define BAR_DEPTH       300
#define TEXT_HEIGHT     16
#define TEXT_MAX_CHARS  128
#define STRIPE_WIDTH    3
#define COMPACT_TEXT_X  8
#define SMALL_ICON_X    6
#define SMALL_ICON_SIZE 16
#define SMALL_TEXT_X    (SMALL_ICON_X + SMALL_ICON_SIZE + 6)
#define BANNER_ICON_X   6
#define BANNER_TEXT_X   (BANNER_ICON_X + 32 + 8)

/// @brief A line of the row: sprites in 2D, a texture otherwise.
static SharedPtr<LabelView> createLine(bool use2D, int width, int maxChars, const IFontRepository* fontRepository,
    VBlankTextureLoader* vblankTextureLoader)
{
    const auto font = fontRepository->GetFont(FontType::Regular10);
    const int height = width > 8 ? TEXT_HEIGHT : 8;
    if (use2D)
        return Label2DView::CreateShared(width, height, maxChars, font);
    return Label3DView::CreateShared(width, height, maxChars, font, vblankTextureLoader);
}

static int getTextX(DenseListItemView::Variant variant)
{
    switch (variant)
    {
        case DenseListItemView::Variant::Compact:
            return COMPACT_TEXT_X;
        case DenseListItemView::Variant::SmallIcon:
            return SMALL_TEXT_X;
        default:
            return BANNER_TEXT_X;
    }
}

DenseListItemView::DenseListItemView(std::unique_ptr<IRomBrowserItemViewModel> viewModel,
    const MaterialColorScheme* materialColorScheme, const IFontRepository* fontRepository,
    VBlankTextureLoader* vblankTextureLoader, Variant variant, int width, FocusStyle focusStyle,
    const Rgb<8, 8, 8>* textColor, bool use2D)
    : BannerListItemView(std::move(viewModel),
        createLine(use2D, width - getTextX(variant) - 4, TEXT_MAX_CHARS, fontRepository, vblankTextureLoader),
        // the banner row shows a second line; the third only has to exist
        variant == Variant::Banner
            ? createLine(use2D, width - getTextX(variant) - 4, 64, fontRepository, vblankTextureLoader)
            : createLine(use2D, 8, 1, fontRepository, vblankTextureLoader),
        createLine(use2D, 8, 1, fontRepository, vblankTextureLoader))
    , _materialColorScheme(materialColorScheme)
    , _focusStyle(focusStyle)
    , _variant(variant)
    , _width(width)
    , _hasTextColor(textColor != nullptr)
    , _use2D(use2D)
    , _textColor(textColor ? *textColor : Rgb<8, 8, 8>())
{ }

void DenseListItemView::Draw(GraphicsContext& graphicsContext)
{
    const int height = GetHeight(_variant);
    if (!graphicsContext.IsVisible(Rectangle(_position, _width, height)))
        return;

    const auto& scheme = *_materialColorScheme;
    // The bar is the list's sliding highlight now; a row only lights up its
    // text and grows its icon as the highlight passes over it.
    const int amount = _focusAmount;
    const auto mix = [amount](const Rgb<8, 8, 8>& a, const Rgb<8, 8, 8>& b)
    {
        return RoundedQuad::Mix(a, b, amount);
    };

    // what the text sits on, for its antialiasing: the screen, and under the
    // highlight the highlight's own body
    const bool block = _focusStyle == FocusStyle::Block;
    const bool hollow = _focusStyle == FocusStyle::Outline || _focusStyle == FocusStyle::Glow;
    const auto focusGround = block ? scheme.primary : (hollow ? scheme.inverseOnSurface : scheme.mainIconBg);
    const auto focusText = block ? scheme.onPrimary : scheme.onSecondaryContainer;
    if (_focusStyle != FocusStyle::Translucent)
    {
        // in 2D the edges of the text are colors of their own, so they take
        // the background's color where the row is
        const auto base = _use2D
            ? Render2D::GroundAt(_position.y + height / 2, scheme.inverseOnSurface)
            : scheme.inverseOnSurface;
        const auto ground = mix(base, focusGround);
        _firstLine->SetBackgroundColor(ground);
        _secondLine->SetBackgroundColor(ground);
    }

    Rgb<8, 8, 8> textColor;
    if (_hasTextColor)
        textColor = _textColor;
    else
        textColor = mix(scheme.onSurface, focusText);
    _firstLine->SetForegroundColor(textColor);

    const int textX = _position.x + getTextX(_variant);
    if (_variant == Variant::Banner)
    {
        // the 10 px fonts sit in the top 13 rows of their 16 px cell
        _firstLine->SetPosition(textX, _position.y + 4);
        _firstLine->Draw(graphicsContext);
        Rgb<8, 8, 8> secondColor = _hasTextColor ? _textColor
            : mix(scheme.onSurfaceVariant, focusText);
        _secondLine->SetForegroundColor(secondColor);
        _secondLine->SetPosition(textX, _position.y + 19);
        _secondLine->Draw(graphicsContext);
        if (_icon)
        {
            const int iconX = _position.x + BANNER_ICON_X;
            const int iconY = _position.y + (height - 32) / 2;
            _icon->SetPosition(iconX, iconY);
            auto& oamManager = graphicsContext.GetOamManager();
            auto before = oamManager.PeekOams();
            _icon->Draw(graphicsContext, mix(scheme.inverseOnSurface, scheme.mainIconBg));
            auto after = oamManager.PeekOams();
            // up to an eighth bigger under the highlight
            if (amount > 0)
                OamScaler::ScaleRange(oamManager, after, before, Point(iconX + 16, iconY + 16), 256 + (amount >> 3));
        }
        return;
    }

    // the 10 px fonts sit in the top 13 rows of their 16 px cell
    _firstLine->SetPosition(textX, _position.y + (height - 13) / 2);
    _firstLine->Draw(graphicsContext);

    if (_variant == Variant::SmallIcon && _icon)
    {
        // the icon is drawn at full size with its top left corner placed so
        // that, halved about its centre, it fills the 16 px square
        const int iconX = _position.x + SMALL_ICON_X;
        const int iconY = _position.y + (height - SMALL_ICON_SIZE) / 2;
        _icon->SetPosition(iconX - 8, iconY - 8);
        auto& oamManager = graphicsContext.GetOamManager();
        auto before = oamManager.PeekOams();
        _icon->Draw(graphicsContext, mix(scheme.inverseOnSurface, scheme.mainIconBg));
        auto after = oamManager.PeekOams();
        // half size, and a little more under the highlight
        OamScaler::ScaleRange(oamManager, after, before, Point(iconX + 8, iconY + 8), 128 + (amount * 20 >> 8));
    }
}
