#pragma once
#include "core/SharedPtr.h"
#include "romBrowser/views/BottomSheetView.h"
#include "gui/views/Label2DView.h"
#include "romBrowser/viewModels/GlobalSettingsViewModel.h"
#include "MenuBottomSheetView.h"

/// @brief The sheet START opens: settings that hold for the whole launcher, laid out like
///        the game menu (two columns of MenuItemViews). Theme goes on to the theme screen,
///        Display hands over to the display sheet, and 75 Hz switches the experimental
///        refresh rate on the spot, with a line under it on how to turn it off blind.
class GlobalSettingsBottomSheetView : public BottomSheetView, public IMenuItemHost
{
    SHARED_ONLY(GlobalSettingsBottomSheetView)

public:
    void InitVram(const VramContext& vramContext) override;
    void Update() override;
    void Draw(GraphicsContext& graphicsContext) override;
    bool HandleInput(const InputProvider& inputProvider, FocusManager& focusManager) override;
    SharedPtr<View> MoveFocus(const SharedPtr<View>& currentFocus,
        FocusMoveDirection direction, View* source) override;
    void Focus(FocusManager& focusManager) override;
    void Activate(int index) override;

    /// @brief Rises higher than the default sheet, for its six rows and the note.
    int GetRestY() const override { return 2; }

protected:
    void Close() override;

private:
    enum Item
    {
        ITEM_THEME = 0,
        ITEM_DISPLAY,
        ITEM_REFRESH_75HZ,
        ITEM_AUTO_START,
        ITEM_KEY_SOUNDS,
        ITEM_SHOW_HIDDEN,
        ITEM_SHOW_UNKNOWN,
        ITEM_GBA_CART,
        ITEM_GBA_SCREEN,
        ITEM_SCREEN_SAVER,
        ITEM_BOOT_INTRO,
        ITEM_COUNT
    };

    SharedPtr<GlobalSettingsViewModel> _viewModel;
    const MaterialColorScheme* _materialColorScheme;
    SharedPtr<Label2DView> _titleLabel;
    SharedPtr<Label2DView> _noteLabel;
    SharedPtr<MenuItemView> _items[ITEM_COUNT];

    bool IsToggle(int index) const;
    bool GetToggle(int index) const;
    const char* GetStateText(int index) const;
    void UpdateNote(int index);
    int _notedItem = -1;
    char _gbaNote[64];

    GlobalSettingsBottomSheetView(SharedPtr<GlobalSettingsViewModel> viewModel,
        const MaterialColorScheme* materialColorScheme, const IFontRepository* fontRepository);

    int FindEntry(int row, int column) const;
    SheetSelector _selector;
};
