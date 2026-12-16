#pragma once
#include "core/SharedPtr.h"
#include "romBrowser/views/BottomSheetView.h"
#include "gui/views/Label2DView.h"
#include "romBrowser/viewModels/FileMenuViewModel.h"
#include "MenuBottomSheetView.h"

/// @brief The sheet SELECT opens: marking, the clipboard and the file actions of the folder
///        shown, laid out like the game menu (two columns of MenuItemViews). What needs a
///        keyboard, a question or a progress bar runs in FileOpsProcess.
class FileMenuBottomSheetView : public BottomSheetView, public IMenuItemHost
{
    SHARED_ONLY(FileMenuBottomSheetView)

public:
    void InitVram(const VramContext& vramContext) override;
    void Update() override;
    void Draw(GraphicsContext& graphicsContext) override;
    bool HandleInput(const InputProvider& inputProvider, FocusManager& focusManager) override;
    SharedPtr<View> MoveFocus(const SharedPtr<View>& currentFocus,
        FocusMoveDirection direction, View* source) override;
    void Focus(FocusManager& focusManager) override;
    void Activate(int index) override;

    /// @brief Rises higher than the default sheet, for its five rows and the note.
    int GetRestY() const override { return 8; }

protected:
    void Close() override;

private:
    enum Item
    {
        ITEM_MULTI_SELECT = 0,
        ITEM_SELECT_ALL,
        ITEM_COPY,
        ITEM_CUT,
        ITEM_PASTE,
        ITEM_RENAME,
        ITEM_NEW_FOLDER,
        ITEM_DELETE,
        ITEM_INFO,
        ITEM_CLEAR_MARKS,
        ITEM_COUNT
    };

    SharedPtr<FileMenuViewModel> _viewModel;
    const MaterialColorScheme* _materialColorScheme;
    SharedPtr<Label2DView> _titleLabel;
    SharedPtr<Label2DView> _noteLabel;
    SharedPtr<MenuItemView> _items[ITEM_COUNT];

    bool IsEnabled(int index) const;
    void UpdateStates();
    void UpdateNote(int index);
    int _notedItem = -1;
    char _states[ITEM_COUNT][12];
    char _shown[ITEM_COUNT][12];

    FileMenuBottomSheetView(SharedPtr<FileMenuViewModel> viewModel,
        const MaterialColorScheme* materialColorScheme, const IFontRepository* fontRepository);

    int FindEntry(int row, int column) const;
    SheetSelector _selector;
};
