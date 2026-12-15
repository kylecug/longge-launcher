#include "common.h"
#include "gui/GraphicsContext.h"
#include "gui/SolidQuad.h"
#include "gui/OamScaler.h"
#include "gui/views/Label3DView.h"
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
    const Rgb<8, 8, 8>* textColor)
    : BannerListItemView(std::move(viewModel),
        Label3DView::CreateShared(width - getTextX(variant) - 4, TEXT_HEIGHT,
            TEXT_MAX_CHARS, fontRepository->GetFont(FontType::Regular10), vblankTextureLoader),
        // the banner row shows a second line; the third only has to exist
        variant == Variant::Banner
            ? Label3DView::CreateShared(width - getTextX(variant) - 4, TEXT_HEIGHT, 64,
                fontRepository->GetFont(FontType::Regular10), vblankTextureLoader)
            : Label3DView::CreateShared(8, 8, 1, fontRepository->GetFont(FontType::Regular10), vblankTextureLoader),
        Label3DView::CreateShared(8, 8, 1, fontRepository->GetFont(FontType::Regular10), vblankTextureLoader))
    , _materialColorScheme(materialColorScheme)
    , _focusStyle(focusStyle)
    , _variant(variant)
    , _width(width)
    , _hasTextColor(textColor != nullptr)
    , _textColor(textColor ? *textColor : Rgb<8, 8, 8>())
{ }

void DenseListItemView::Draw(GraphicsContext& graphicsContext)
{
    const int height = GetHeight(_variant);
    if (!graphicsContext.IsVisible(Rectangle(_position, _width, height)))
        return;

    const auto& scheme = *_materialColorScheme;
    if (_isFocused)
    {
        switch (_focusStyle)
        {
            case FocusStyle::Stripe:
            {
                SolidQuad::Draw(_position.x, _position.y, STRIPE_WIDTH, height, BAR_DEPTH, scheme.primary);
                SolidQuad::Draw(_position.x + STRIPE_WIDTH, _position.y, _width - STRIPE_WIDTH, height,
                    BAR_DEPTH, scheme.mainIconBg);
                break;
            }
            case FocusStyle::Ring:
            {
                const int x = _position.x;
                const int y = _position.y;
                SolidQuad::Draw(x, y, _width, 2, BAR_DEPTH, scheme.primary);
                SolidQuad::Draw(x, y + height - 2, _width, 2, BAR_DEPTH, scheme.primary);
                SolidQuad::Draw(x, y + 2, 2, height - 4, BAR_DEPTH, scheme.primary);
                SolidQuad::Draw(x + _width - 2, y + 2, 2, height - 4, BAR_DEPTH, scheme.primary);
                SolidQuad::Draw(x + 2, y + 2, _width - 4, height - 4, BAR_DEPTH, scheme.mainIconBg);
                break;
            }
            case FocusStyle::Translucent:
            {
                // its own polygon id, so the text drawn over it still shows
                SolidQuad::Draw(_position.x, _position.y, _width, height, BAR_DEPTH, scheme.primary, 12, 2);
                SolidQuad::Draw(_position.x, _position.y, STRIPE_WIDTH, height, BAR_DEPTH - 1, scheme.primary);
                break;
            }
        }
    }

    Rgb<8, 8, 8> textColor;
    if (_hasTextColor)
        textColor = _textColor;
    else
        textColor = _isFocused ? scheme.onSecondaryContainer : scheme.onSurface;
    _firstLine->SetForegroundColor(textColor);

    const int textX = _position.x + getTextX(_variant);
    if (_variant == Variant::Banner)
    {
        // the 10 px fonts sit in the top 13 rows of their 16 px cell
        _firstLine->SetPosition(textX, _position.y + 4);
        _firstLine->Draw(graphicsContext);
        Rgb<8, 8, 8> secondColor = _hasTextColor ? _textColor
            : (_isFocused ? scheme.onSecondaryContainer : scheme.onSurfaceVariant);
        _secondLine->SetForegroundColor(secondColor);
        _secondLine->SetPosition(textX, _position.y + 19);
        _secondLine->Draw(graphicsContext);
        if (_icon)
        {
            _icon->SetPosition(_position.x + BANNER_ICON_X, _position.y + (height - 32) / 2);
            _icon->Draw(graphicsContext, _isFocused ? scheme.mainIconBg : scheme.inverseOnSurface);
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
        _icon->Draw(graphicsContext, _isFocused ? scheme.mainIconBg : scheme.inverseOnSurface);
        auto after = oamManager.PeekOams();
        OamScaler::HalveRange(oamManager, after, before, Point(iconX + 8, iconY + 8));
    }
}
