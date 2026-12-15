#pragma once
#include "gui/views/RecyclerView.h"
#include "RomBrowserDisplayMode.h"
#include "BannerListFileRecyclerAdapter.h"

/// @brief The three vertical lists: the theme's banner rows, the compact file
///        name list and the half size icon list. They share the app bar on the
///        left and differ only in their rows.
class RomBrowserBannerListDisplayMode : public RomBrowserDisplayMode
{
public:
    static const RomBrowserBannerListDisplayMode sInstance;
    static const RomBrowserBannerListDisplayMode sCompactInstance;
    static const RomBrowserBannerListDisplayMode sSmallIconInstance;

    bool IsVertical() const override { return true; }

    SharedPtr<AppBarView> CreateAppBarView(const IRomBrowserViewFactory* romBrowserViewFactory,
        int startButtonCount, int endButtonCount) const override
    {
        return romBrowserViewFactory->CreateAppBarView(0, 0,
            AppBarView::Orientation::Vertical, startButtonCount, endButtonCount);
    }

    SharedPtr<RecyclerViewBase> CreateRecyclerView(const IRomBrowserViewFactory* romBrowserViewFactory) const override
    {
        int width, height, spacing;
        romBrowserViewFactory->GetBannerListItemSize(width, height, spacing);
        auto recyclerView = RecyclerView::CreateShared(42, 0, 256 - 42, 192, RecyclerView::Mode::VerticalList);
        if (_kind == BannerListFileRecyclerAdapter::Kind::Banner)
        {
            recyclerView->SetPadding(0, 3);
            recyclerView->SetItemSpacing(0, spacing);
        }
        else
        {
            // dense rows touch: the focus bar is what sets one apart
            recyclerView->SetPadding(0, 2);
            recyclerView->SetItemSpacing(0, 0);
        }
        return recyclerView;
    }

    SharedPtr<FileRecyclerAdapter> CreateRecyclerAdapter(
        RomBrowserViewModel* viewModel, const IThemeFileIconFactory* themeFileIconFactory,
        const IRomBrowserViewFactory* romBrowserViewFactory, VBlankTextureLoader* vblankTextureLoader) const override
    {
        return SharedPtr<BannerListFileRecyclerAdapter>::MakeShared(viewModel->GetRomBrowserController(),
            &viewModel->GetFileInfoManager(), viewModel->GetIoTaskQueue(), themeFileIconFactory,
            romBrowserViewFactory, vblankTextureLoader, _kind);
    }

private:
    BannerListFileRecyclerAdapter::Kind _kind;

    constexpr explicit RomBrowserBannerListDisplayMode(
        BannerListFileRecyclerAdapter::Kind kind = BannerListFileRecyclerAdapter::Kind::Banner)
        : _kind(kind) { }
};
