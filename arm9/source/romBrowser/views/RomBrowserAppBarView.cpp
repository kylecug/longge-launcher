#include "common.h"
#include "../viewModels/RomBrowserAppBarViewModel.h"
#include "gui/GraphicsContext.h"
#include "gui/VramContext.h"
#include "backIcon.h"
#include "settingsIcon.h"
#include "moreIcon.h"
#include "gbaIcon.h"
#include "hGridIcon.h"
#include "vGridIcon.h"
#include "bannerListIcon.h"
#include "coverflowIcon.h"
#include "listIcon.h"
#include "gui/IVramManager.h"
#include "../DisplayMode/RomBrowserDisplayMode.h"
#include "RomBrowserAppBarView.h"

RomBrowserAppBarView::RomBrowserAppBarView(
    RomBrowserAppBarViewModel* viewModel, const RomBrowserDisplayMode& displayMode,
    const IRomBrowserViewFactory* romBrowserViewFactory)
    : _viewModel(viewModel)
{
    // The four icon buttons (back, menu, display settings, GBA slot) are gone: B goes up a
    // level, Y opens the menu, START has the display settings and the GBA slot page. What
    // is left of the bar is the strip with the pages, which L and R move along; it takes no
    // focus, so the focus code around it keeps working.
    // The children of a container are not owned by it: the strip is kept here, or it would be
    // freed at the end of this constructor and the container would hold a dangling child.
    _tabs = romBrowserViewFactory->CreatePageTabsView(_viewModel);
    if (_tabs)
        AddChildTail(_tabs.GetPointer());
}

void RomBrowserAppBarView::InitVram(const VramContext& vramContext)
{
    ViewContainer::InitVram(vramContext);
}

SharedPtr<View> RomBrowserAppBarView::MoveFocus(const SharedPtr<View>& currentFocus, FocusMoveDirection direction, View* source)
{
    // nothing in the bar to move focus to
    return nullptr;
}
