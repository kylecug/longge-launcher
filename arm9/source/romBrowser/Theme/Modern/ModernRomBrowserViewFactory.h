#pragma once
#include "../Material/MaterialRomBrowserViewFactory.h"
#include "themes/modern/ModernPalette.h"

/// @brief The modern themes' views: the material views on the modern colors,
///        with slim banner rows and the accent following the focused icon.
class ModernRomBrowserViewFactory : public MaterialRomBrowserViewFactory
{
public:
    ModernRomBrowserViewFactory(const MaterialColorScheme* materialColorScheme,
        const IFontRepository* fontRepository, ModernPalette* palette)
        : MaterialRomBrowserViewFactory(materialColorScheme, fontRepository), _palette(palette) { }

    SharedPtr<BannerListItemView> CreateBannerListItemView(std::unique_ptr<IRomBrowserItemViewModel> viewModel,
        VBlankTextureLoader* vblankTextureLoader) const override
    {
        return DenseListItemView::CreateShared(std::move(viewModel), _materialColorScheme, _fontRepository,
            vblankTextureLoader, DenseListItemView::Variant::Banner, DenseListItemView::kWidth,
            GetDenseFocusStyle(), nullptr);
    }

    void GetBannerListItemSize(int& width, int& height, int& spacing) const override
    {
        width = DenseListItemView::kWidth;
        height = DenseListItemView::kBannerHeight;
        spacing = 1;
    }

    SharedPtr<BannerView> CreateFileInfoView() const override
    {
        auto view = MaterialFileInfoCardView::CreateShared(_materialColorScheme, _fontRepository);
        view->SetAccentPalette(_palette);
        return view;
    }

protected:
    DenseListItemView::FocusStyle GetDenseFocusStyle() const override
    {
        return _palette->GetStyle() == ModernStyle::Handheld
            ? DenseListItemView::FocusStyle::Ring
            : DenseListItemView::FocusStyle::Stripe;
    }

private:
    ModernPalette* _palette;
};
