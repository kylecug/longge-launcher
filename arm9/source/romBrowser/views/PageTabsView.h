#pragma once
#include "gui/views/ViewContainer.h"
#include "gui/views/Label2DView.h"
#include "../BrowserPage.h"

class RomBrowserAppBarViewModel;
class MaterialColorScheme;
class IFontRepository;

/// @brief The strip along the top of the main screen with the name of every page, the one shown
///        now in brackets: L and R move along it. It is one label, so it costs one palette row
///        of the sprite palette manager, which has only 16 for the whole screen (a label that
///        finds none to use hangs the launcher).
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
    SharedPtr<Label2DView> _label;
    char _text[96] = "";
    /// @brief What the text was made from: the page, the pages there are, the marks.
    u32 _textKey = 0xFFFFFFFF;

    PageTabsView(RomBrowserAppBarViewModel* viewModel, const MaterialColorScheme* materialColorScheme,
        const IFontRepository* fontRepository);
};
