#pragma once
#include "gui/views/ViewContainer.h"
#include "gui/views/Label2DView.h"
#include "../BrowserPage.h"

class RomBrowserAppBarViewModel;
class MaterialColorScheme;
class IFontRepository;

/// @brief The strip along the top of the main screen with the name of every page, the one
///        shown now in the theme's accent: L and R move along it.
class PageTabsView : public ViewContainer
{
    SHARED_ONLY(PageTabsView)

public:
    Rectangle GetBounds() const override { return Rectangle(0, 0, 256, HEIGHT); }

    void Update() override;
    void Draw(GraphicsContext& graphicsContext) override;

    static constexpr int HEIGHT = 16;

private:
    RomBrowserAppBarViewModel* _viewModel;
    const MaterialColorScheme* _materialColorScheme;
    SharedPtr<Label2DView> _labels[(int)BrowserPage::Count];

    PageTabsView(RomBrowserAppBarViewModel* viewModel, const MaterialColorScheme* materialColorScheme,
        const IFontRepository* fontRepository);
};
