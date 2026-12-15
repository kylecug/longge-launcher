#pragma once
#include "gui/Render2D.h"
#include "../Material/MaterialRomBrowserViewFactory.h"
#include "themes/modern/ModernPalette.h"
#include "romBrowser/views/TopClockView.h"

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
            GetDenseFocusStyle(), nullptr, Render2D::sEnabled);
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

    SharedPtr<View> CreateTopClockView() const override
    {
        auto view = TopClockView::CreateShared(_materialColorScheme, _fontRepository);
        view->SetPosition(14, 10);
        return view;
    }

    // the clock has the left half above the card, so a cover goes to the right
    Point GetTopCoverPosition() const override
    {
        return Point(142, 12);
    }

protected:
    bool HasDenseBannerList() const override { return true; }

    DenseListItemView::FocusStyle GetDenseFocusStyle() const override
    {
        switch (_palette->GetLook().focus)
        {
            case ModernLook::Focus::Stripe:  return DenseListItemView::FocusStyle::Stripe;
            case ModernLook::Focus::Ring:    return DenseListItemView::FocusStyle::Ring;
            case ModernLook::Focus::Glow:    return DenseListItemView::FocusStyle::Glow;
            case ModernLook::Focus::Outline: return DenseListItemView::FocusStyle::Outline;
            case ModernLook::Focus::Block:   return DenseListItemView::FocusStyle::Block;
            default: break;
        }
        return _palette->GetStyle() == ModernStyle::Handheld
            ? DenseListItemView::FocusStyle::Ring
            : DenseListItemView::FocusStyle::Stripe;
    }

    int GetCornerPercent() const override { return _palette->GetLook().cornerPercent; }

private:
    ModernPalette* _palette;
};
