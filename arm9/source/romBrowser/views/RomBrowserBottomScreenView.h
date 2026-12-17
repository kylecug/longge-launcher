#pragma once
#include "gui/views/View.h"
#include "classicUi/ClassicBrowserView.h"
#include "../viewModels/RomBrowserBottomScreenViewModel.h"

class IThemeFileIconFactory;
class IFontRepository;

/// @brief The bottom screen of the browser: the classic screen (tabs, list, footer) in the
///        style of the Longge SC firmware. It takes the focus for good; the d-pad comes to it
///        through MoveFocus.
class RomBrowserBottomScreenView : public View
{
    SHARED_ONLY(RomBrowserBottomScreenView)

public:
    void InitVram(const VramContext& vramContext) override;
    void Update() override;
    void Draw(GraphicsContext& graphicsContext) override;
    void VBlank() override;

    Rectangle GetBounds() const override
    {
        return Rectangle(0, 0, 256, 192);
    }

    SharedPtr<View> MoveFocus(const SharedPtr<View>& currentFocus, FocusMoveDirection direction, View* source) override;

    void Focus(FocusManager& focusManager);

    bool HandleInput(const InputProvider& inputProvider, FocusManager& focusManager) override;
    void HandlePenDown(const Point& touchPoint, FocusManager& focusManager) override;

    void RomBrowserViewModelInvalidated(const VramContext& vramContext);

    /// @brief There is no app bar any more; kept for the callers that ask.
    bool IsAppBarFocused(const FocusManager& focusManager) const { return false; }

private:
    RomBrowserBottomScreenViewModel* _viewModel;
    SharedPtr<ClassicBrowserView> _classic;

    RomBrowserBottomScreenView(
        RomBrowserBottomScreenViewModel* viewModel,
        const IThemeFileIconFactory* themeFileIconFactory,
        const IFontRepository* fontRepository);
};
