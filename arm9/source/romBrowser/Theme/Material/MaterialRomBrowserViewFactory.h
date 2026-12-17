#pragma once
#include "romBrowser/views/PageTabsView.h"
#include "gui/Render2D.h"
#include "MaterialIconGridItemView.h"
#include "MaterialBannerListItemView.h"
#include "MaterialFileInfoCardView.h"
#include "../IRomBrowserViewFactory.h"
#include "romBrowser/viewModels/RomBrowserViewModel.h"
#include "CarouselRecyclerView.h"
#include "MaterialCoverFlowFileRecyclerAdapter.h"
#include "MaterialAppBarView.h"
#include "romBrowser/views/DenseListItemView.h"
#include "romBrowser/views/SelectionHighlights.h"
#include "romBrowser/views/SpriteHighlights.h"
#include "romBrowser/views/TopClockView.h"

class MaterialColorScheme;
class IFontRepository;

class MaterialRomBrowserViewFactory : public IRomBrowserViewFactory
{
public:
    MaterialRomBrowserViewFactory(const MaterialColorScheme* materialColorScheme,
        const IFontRepository* fontRepository)
        : _materialColorScheme(materialColorScheme), _fontRepository(fontRepository) { }

    SharedPtr<IconGridItemView> CreateIconGridItemView(std::unique_ptr<IRomBrowserItemViewModel> viewModel) const override
    {
        return MaterialIconGridItemView::CreateShared(std::move(viewModel), _materialColorScheme);
    }

    IconGridItemView::VramToken UploadIconGridItemViewGraphics(
        const VramContext& vramContext) const override
    {
        return MaterialIconGridItemView::UploadGraphics(vramContext);
    }

    SharedPtr<BannerListItemView> CreateBannerListItemView(std::unique_ptr<IRomBrowserItemViewModel> viewModel,
        VBlankTextureLoader* vblankTextureLoader) const override
    {
        return MaterialBannerListItemView::CreateShared(std::move(viewModel), _materialColorScheme, _fontRepository);
    }

    BannerListItemView::VramToken UploadBannerListItemViewGraphics(
        const VramContext& vramContext) const override
    {
        return MaterialBannerListItemView::UploadGraphics(vramContext);
    }

    SharedPtr<BannerListItemView> CreateDenseListItemView(std::unique_ptr<IRomBrowserItemViewModel> viewModel,
        VBlankTextureLoader* vblankTextureLoader, bool smallIcon) const override
    {
        return DenseListItemView::CreateShared(std::move(viewModel), _materialColorScheme, _fontRepository,
            vblankTextureLoader, smallIcon ? DenseListItemView::Variant::SmallIcon : DenseListItemView::Variant::Compact, DenseListItemView::kWidth, GetDenseFocusStyle(), nullptr, Render2D::sEnabled);
    }

    SharedPtr<AppBarView> CreateAppBarView(int x, int y, AppBarView::Orientation orientation,
        int startButtonCount, int endButtonCount) const override
    {
        return MaterialAppBarView::CreateShared(x, y, orientation, startButtonCount, endButtonCount, _materialColorScheme);
    }

    SharedPtr<View> CreatePageTabsView(RomBrowserAppBarViewModel* viewModel) const override
    {
        return PageTabsView::CreateShared(viewModel, _materialColorScheme, _fontRepository);
    }

    SharedPtr<BannerView> CreateFileInfoView() const override
    {
        return MaterialFileInfoCardView::CreateShared(_materialColorScheme, _fontRepository);
    }

    SharedPtr<RecyclerViewBase> CreateCoverFlowRecyclerView() const override
    {
        return CarouselRecyclerView::CreateShared(_materialColorScheme);
    }

    SharedPtr<FileRecyclerAdapter> CreateCoverFlowRecyclerAdapter(
        RomBrowserViewModel* viewModel, const IThemeFileIconFactory* themeFileIconFactory,
        VBlankTextureLoader* vblankTextureLoader) const override
    {
        return SharedPtr<MaterialCoverFlowFileRecyclerAdapter>::MakeShared(viewModel->GetRomBrowserController(),
            &viewModel->GetFileInfoManager(), viewModel->GetIoTaskQueue(),
            themeFileIconFactory, this, vblankTextureLoader, &viewModel->GetCoverRepository());
    }

    // the classic screen's top: the clock and the week at the left, a cover (when the game has
    // one) at the right, the game's card under both
    SharedPtr<View> CreateTopClockView() const override
    {
        auto view = TopClockView::CreateShared(_materialColorScheme, _fontRepository);
        view->SetPosition(14, 10);
        return view;
    }

    Point GetTopCoverPosition() const override
    {
        return Point(142, 12);
    }

    TopStripElementLayout GetTopLaunchInfoLayout() const override
    {
        // The game's markers sit centred over the icon of the file info card
        // (at x 24, 32 px wide) and astride the card's top edge, which runs at
        // y 119: the glyphs sit a little high in their 16 px tiles, so the
        // tiles start three rows under the halfway point to read as centred
        // on the edge.
        return { Point(40, 114), false, true, true };
    }

    ISelectionHighlight* GetListSelectionHighlight(bool dense) const override
    {
        if (!dense && !HasDenseBannerList())
            return nullptr;
        if (Render2D::sEnabled)
        {
            if (!_listSpriteHighlight)
                _listSpriteHighlight = std::make_unique<DenseListSpriteHighlight>(_materialColorScheme);
            _listSpriteHighlight->SetStyle(GetDenseFocusStyle());
            _listSpriteHighlight->SetCornerPercent(GetCornerPercent());
            return _listSpriteHighlight.get();
        }
        if (!_listHighlight)
            _listHighlight = std::make_unique<DenseListHighlight>(_materialColorScheme);
        _listHighlight->SetStyle(GetDenseFocusStyle());
        _listHighlight->SetCornerPercent(GetCornerPercent());
        return _listHighlight.get();
    }

    ISelectionHighlight* GetIconGridSelectionHighlight() const override
    {
        if (Render2D::sEnabled)
        {
            if (!_gridSpriteHighlight)
                _gridSpriteHighlight = std::make_unique<IconGridSpriteHighlight>(_materialColorScheme);
            _gridSpriteHighlight->SetCornerPercent(GetCornerPercent());
            return _gridSpriteHighlight.get();
        }
        if (!_gridHighlight)
            _gridHighlight = std::make_unique<IconGridHighlight>(_materialColorScheme);
        _gridHighlight->SetCornerPercent(GetCornerPercent());
        return _gridHighlight.get();
    }

protected:
    const MaterialColorScheme* _materialColorScheme;
    const IFontRepository* _fontRepository;
    mutable std::unique_ptr<DenseListHighlight> _listHighlight;
    mutable std::unique_ptr<IconGridHighlight> _gridHighlight;
    mutable std::unique_ptr<DenseListSpriteHighlight> _listSpriteHighlight;
    mutable std::unique_ptr<IconGridSpriteHighlight> _gridSpriteHighlight;

    /// @brief True when the banner list's rows are dense rows too.
    virtual bool HasDenseBannerList() const { return false; }

    /// @brief How round the selection's corners are, 100 = the usual.
    virtual int GetCornerPercent() const { return 100; }

    virtual DenseListItemView::FocusStyle GetDenseFocusStyle() const
    {
        return DenseListItemView::FocusStyle::Stripe;
    }
};
