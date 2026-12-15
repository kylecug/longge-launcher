#pragma once
#include "BannerListItemView.h"
#include "core/math/Rgb.h"

class MaterialColorScheme;
class IFontRepository;
class VBlankTextureLoader;

/// @brief A list row drawn with 3D text, so it works
///        on any background, a custom theme's picture included. The compact
///        row shows the file name alone on a row a little taller than the
///        text; the small icon row puts the game's icon at half size before
///        its title; the banner row of the modern themes shows the full icon
///        with the title over a second, dimmer line.
class DenseListItemView : public BannerListItemView
{
    SHARED_ONLY(DenseListItemView)

public:
    enum class FocusStyle
    {
        /// @brief A filled bar with an accent stripe down its left edge.
        Stripe,
        /// @brief A filled bar with an accent outline, the handheld look.
        Ring,
        /// @brief A see-through bar in the accent color, for a picture background.
        Translucent,
        /// @brief A bright accent ring with a soft halo, the neon look.
        Glow,
        /// @brief Only a thin accent outline, nothing filled.
        Outline,
        /// @brief A solid accent block with the text over it.
        Block
    };

    enum class Variant
    {
        Compact,
        SmallIcon,
        Banner
    };

    /// @brief Row width: the list's, right of the app bar, less a pixel each side.
    static constexpr int kWidth = 256 - 42 - 2;
    static constexpr int kCompactHeight = 14;
    static constexpr int kSmallIconHeight = 18;
    static constexpr int kBannerHeight = 36;

    static constexpr int GetHeight(Variant variant)
    {
        return variant == Variant::Compact ? kCompactHeight
            : variant == Variant::SmallIcon ? kSmallIconHeight
            : kBannerHeight;
    }

    void Draw(GraphicsContext& graphicsContext) override;

    void SetFocusAmount(int amount) override { _focusAmount = amount; }

    Rectangle GetBounds() const override
    {
        return Rectangle(_position, _width, GetHeight(_variant));
    }

private:
    const MaterialColorScheme* _materialColorScheme;
    FocusStyle _focusStyle;
    Variant _variant;
    int _width;
    bool _hasTextColor;
    /// @brief Text drawn with sprites over the 2D background (see Render2D).
    bool _use2D;
    int _focusAmount = 0;
    Rgb<8, 8, 8> _textColor;

    DenseListItemView(std::unique_ptr<IRomBrowserItemViewModel> viewModel,
        const MaterialColorScheme* materialColorScheme, const IFontRepository* fontRepository,
        VBlankTextureLoader* vblankTextureLoader, Variant variant, int width, FocusStyle focusStyle,
        const Rgb<8, 8, 8>* textColor, bool use2D = false);
};
