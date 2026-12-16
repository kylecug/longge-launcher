#pragma once
#include <memory>
#include "core/SharedPtr.h"
#include "core/math/Point.h"
#include "../views/IconGridItemView.h"
#include "../views/BannerListItemView.h"
#include "../views/AppBarView.h"
#include "../views/BannerView.h"
#include "gui/views/RecyclerViewBase.h"

class VramContext;
class VBlankTextureLoader;
class RomBrowserViewModel;
class IThemeFileIconFactory;
class RomBrowserAppBarViewModel;
class FileRecyclerAdapter;
class IRomBrowserItemViewModel;
class ISelectionHighlight;

// Where the selected game's markers (star, check, heart) go. Unless centered,
// position is the top-right corner of their pill, which grows to the left;
// centered, it is the middle of the row's top edge. hidden suppresses the pill
// and its markers entirely.
struct TopStripElementLayout
{
    Point position;
    bool hidden;
    // Centred on position.x when set - one marker or three, the row keeps its
    // middle there - and laid out to the left of position otherwise, which is
    // then the pill's top-right corner.
    bool centered = false;
    // Drawn straight on the screen, with no pill under them, as two-tone
    // outlined sprites that read on any art. Material does this above the icon
    // of its card, and so does a custom theme that does not place the markers
    // itself; one that does keeps the pill where it put it.
    bool bare = false;
};

class IRomBrowserViewFactory
{
public:
    virtual ~IRomBrowserViewFactory() = 0;

    virtual SharedPtr<IconGridItemView> CreateIconGridItemView(std::unique_ptr<IRomBrowserItemViewModel> viewModel) const = 0;
    virtual IconGridItemView::VramToken UploadIconGridItemViewGraphics(
        const VramContext& vramContext) const { return IconGridItemView::VramToken(0); }

    virtual SharedPtr<BannerListItemView> CreateBannerListItemView(std::unique_ptr<IRomBrowserItemViewModel> viewModel,
        VBlankTextureLoader* vblankTextureLoader) const = 0;
    virtual BannerListItemView::VramToken UploadBannerListItemViewGraphics(
        const VramContext& vramContext) const { return BannerListItemView::VramToken(0); }

    virtual SharedPtr<AppBarView> CreateAppBarView(int x, int y, AppBarView::Orientation orientation,
        int startButtonCount, int endButtonCount) const = 0;

    virtual SharedPtr<BannerView> CreateFileInfoView() const = 0;
    /// @brief The strip with the names of the pages along the top of the main screen, or
    ///        nothing for a theme that has none.
    virtual SharedPtr<View> CreatePageTabsView(RomBrowserAppBarViewModel* viewModel) const { return nullptr; }

    virtual SharedPtr<RecyclerViewBase> CreateCoverFlowRecyclerView() const = 0;

    virtual SharedPtr<FileRecyclerAdapter> CreateCoverFlowRecyclerAdapter(
        RomBrowserViewModel* viewModel, const IThemeFileIconFactory* themeFileIconFactory,
        VBlankTextureLoader* vblankTextureLoader) const = 0;

    virtual Point GetTopCoverPosition() const = 0;

    /// @brief The clock and week for the top screen, or nothing for a theme without one.
    virtual SharedPtr<View> CreateTopClockView() const { return nullptr; }

    virtual TopStripElementLayout GetTopLaunchInfoLayout() const = 0;

    /// @brief Row geometry of the banner list: the size of one row and the
    ///        gap between rows. The defaults are the material ones.
    virtual void GetBannerListItemSize(int& width, int& height, int& spacing) const
    {
        width = 203;
        height = 44;
        spacing = 3;
    }

    /// @brief A row of the two dense lists: the compact one, the file name
    ///        alone on a row a little taller than the text, and the one with a
    ///        half size icon before the game's title.
    /// @param smallIcon True for the half size icon list, false for the compact one.
    virtual SharedPtr<BannerListItemView> CreateDenseListItemView(
        std::unique_ptr<IRomBrowserItemViewModel> viewModel,
        VBlankTextureLoader* vblankTextureLoader, bool smallIcon) const = 0;

    /// @brief The sliding selection of a list, or nullptr when its rows show
    ///        their selection themselves.
    /// @param dense True for the compact and small icon lists, false for the banner list.
    virtual ISelectionHighlight* GetListSelectionHighlight(bool dense) const { return nullptr; }

    /// @brief The sliding selection of the icon grids, or nullptr when the
    ///        cells show their selection themselves.
    virtual ISelectionHighlight* GetIconGridSelectionHighlight() const { return nullptr; }
};

inline IRomBrowserViewFactory::~IRomBrowserViewFactory() { }
