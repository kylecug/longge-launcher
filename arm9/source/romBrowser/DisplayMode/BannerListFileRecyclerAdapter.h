#pragma once
#include "../FileRecyclerAdapter.h"
#include "../views/BannerListItemView.h"

class TaskQueueBase;
class IRomBrowserViewFactory;

class BannerListFileRecyclerAdapter : public FileRecyclerAdapter
{
public:
    /// @brief What the rows show.
    enum class Kind
    {
        /// @brief The theme's banner rows: icon and up to three lines of title.
        Banner,
        /// @brief The file name alone, on a row a little taller than the text.
        Compact,
        /// @brief A half size icon and the first line of the title.
        SmallIcon
    };

    BannerListFileRecyclerAdapter(IRomBrowserController* romBrowserController, FileInfoManager* fileInfoManager,
        TaskQueueBase* taskQueue, const IThemeFileIconFactory* themeFileIconFactory,
        const IRomBrowserViewFactory* romBrowserViewFactory,
        VBlankTextureLoader* vblankTextureLoader, Kind kind = Kind::Banner)
        : FileRecyclerAdapter(romBrowserController, fileInfoManager, taskQueue, themeFileIconFactory)
        , _romBrowserViewFactory(romBrowserViewFactory)
        , _vblankTextureLoader(vblankTextureLoader)
        , _kind(kind) { }

    void GetViewSize(int& width, int& height) const override;
    SharedPtr<View> CreateView() const override;
    void BindView(SharedPtr<View> view, int index) const override;

    void InitVram(const VramContext& vramContext) override;

    ISelectionHighlight* GetSelectionHighlight() const override;

private:
    const IRomBrowserViewFactory* _romBrowserViewFactory;
    BannerListItemView::VramToken _bannerListItemViewGraphics;
    VBlankTextureLoader* _vblankTextureLoader;
    Kind _kind;

    void BindView(SharedPtr<View> view, int index,
        const InternalFileInfo* internalFileInfo) const override;
    IRomBrowserItemViewModel& GetViewModel(const SharedPtr<View>& view) const override;
    void UnbindView(const SharedPtr<View>& view, int index) const override;
};
