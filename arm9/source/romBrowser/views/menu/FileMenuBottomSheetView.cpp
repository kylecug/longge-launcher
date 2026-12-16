#include "common.h"
#include <iterator>
#include <libtwl/dma/dmaNitro.h>
#include "gui/GraphicsContext.h"
#include "gui/VramContext.h"
#include "gui/IVramManager.h"
#include "gui/input/InputProvider.h"
#include "gui/FocusManager.h"
#include "themes/material/MaterialColorScheme.h"
#include "themes/IFontRepository.h"
#include "../MarkerColors.h"
#include "cheatSelector.h"
#include "checkIcon.h"
#include "listIcon.h"
#include "copyIcon.h"
#include "cutIcon.h"
#include "pasteIcon.h"
#include "renameIcon.h"
#include "plusIcon.h"
#include "trashIcon.h"
#include "infoIcon.h"
#include "backIcon.h"
#include <string.h>
#include "core/mini-printf.h"
#include "FileMenuBottomSheetView.h"

// The same grid as the game menu (see MenuBottomSheetView.cpp).
#define TITLE_X             20
#define TITLE_Y             13
#define ITEMS_X             16
#define CELL_WIDTH          112
// the sheet rises to y 8 (GetRestY): five rows and the note fit under it
#define ROWS_Y              30
#define ROW_SPACING         25
#define NOTE_X              20
#define NOTE_DY             6
#define NOTE_WIDTH          216

namespace
{
    struct SettingsEntry
    {
        const char* name;
        int row;
        int column;
    };
}

// In the order of FileMenuBottomSheetView::Item.
static constexpr SettingsEntry kEntries[] =
{
    { "Select", 0, 0 },
    { "Select all", 0, 1 },
    { "Copy", 1, 0 },
    { "Cut", 1, 1 },
    { "Paste", 2, 0 },
    { "Rename", 2, 1 },
    { "New folder", 3, 0 },
    { "Delete", 3, 1 },
    { "Info", 4, 0 },
    { "Clear", 4, 1 }
};

// The line under the grid explains the focused entry.
static const char* const kNotes[] =
{
    "On: A marks and unmarks items, nothing opens.",
    "Marks everything in this folder.",
    "Copies the marked items, or the highlighted one.",
    "Like Copy, but the originals go once pasted.",
    "Puts what was copied or cut in this folder.",
    "Gives the highlighted item another name.",
    "Makes a folder here.",
    "Deletes the marked items, or the highlighted one.",
    "Size, date and what a folder holds.",
    "Unmarks everything that is marked."
};

bool FileMenuBottomSheetView::IsEnabled(int index) const
{
    switch (index)
    {
        case ITEM_COPY:
        case ITEM_CUT:
        case ITEM_DELETE:
            return _viewModel->GetTargetCount() != 0;
        case ITEM_RENAME:
        case ITEM_INFO:
            return _viewModel->GetTargetCount() != 0;
        case ITEM_PASTE:
            return _viewModel->GetClipboardCount() != 0;
        case ITEM_CLEAR_MARKS:
            return _viewModel->GetMarkedCount() != 0;
        default:
            return true;
    }
}

void FileMenuBottomSheetView::UpdateStates()
{
    for (int i = 0; i < ITEM_COUNT; i++)
    {
        _states[i][0] = 0;
        switch (i)
        {
            case ITEM_MULTI_SELECT:
                mini_snprintf(_states[i], sizeof(_states[i]), "%s", _viewModel->IsMultiSelect() ? "On" : "Off");
                break;
            case ITEM_PASTE:
                if (_viewModel->GetClipboardCount())
                    mini_snprintf(_states[i], sizeof(_states[i]), "%d", (int)_viewModel->GetClipboardCount());
                break;
            case ITEM_CLEAR_MARKS:
                if (_viewModel->GetMarkedCount())
                    mini_snprintf(_states[i], sizeof(_states[i]), "%d", (int)_viewModel->GetMarkedCount());
                break;
        }
        _items[i]->SetEnabled(IsEnabled(i));
        const bool hasState = i == ITEM_MULTI_SELECT || i == ITEM_PASTE || i == ITEM_CLEAR_MARKS;
        if (hasState && strcmp(_states[i], _shown[i]) != 0)
        {
            strcpy(_shown[i], _states[i]);
            _items[i]->SetStateText(_shown[i]);
        }
    }
}

FileMenuBottomSheetView::FileMenuBottomSheetView(SharedPtr<FileMenuViewModel> viewModel,
    const MaterialColorScheme* materialColorScheme, const IFontRepository* fontRepository)
    : _viewModel(std::move(viewModel))
    , _materialColorScheme(materialColorScheme)
{
    _titleLabel = Label2DView::CreateShared(128, 16, 25, fontRepository->GetFont(FontType::Medium11));
    _titleLabel->SetText("Files");
    AddChildTail(_titleLabel.GetPointer());

    static_assert(std::size(kEntries) == ITEM_COUNT, "one entry per item");
    for (int i = 0; i < ITEM_COUNT; i++)
    {
        _states[i][0] = 0;
        _shown[i][0] = 0;
        const bool hasState = i == ITEM_MULTI_SELECT || i == ITEM_PASTE || i == ITEM_CLEAR_MARKS;
        _items[i] = MenuItemView::CreateShared(this, i, CELL_WIDTH, kEntries[i].name, hasState ? "" : nullptr,
            materialColorScheme->primary, materialColorScheme, fontRepository);
        AddChildTail(_items[i].GetPointer());
    }

    UpdateStates();

    _noteLabel = Label2DView::CreateShared(NOTE_WIDTH, 16, 64, fontRepository->GetFont(FontType::Medium7_5));
    _noteLabel->SetText(kNotes[ITEM_MULTI_SELECT]);
    _notedItem = ITEM_MULTI_SELECT;
    AddChildTail(_noteLabel.GetPointer());
}

void FileMenuBottomSheetView::InitVram(const VramContext& vramContext)
{
    BottomSheetView::InitVram(vramContext);

    const auto objVramManager = vramContext.GetObjVramManager();
    if (!objVramManager)
        return;
    static const unsigned int* const kTiles[ITEM_COUNT] =
        { checkIconTiles, listIconTiles, copyIconTiles, cutIconTiles, pasteIconTiles, renameIconTiles,
          plusIconTiles, trashIconTiles, infoIconTiles, backIconTiles };
    static const u32 kTilesLength[ITEM_COUNT] =
        { checkIconTilesLen, listIconTilesLen, copyIconTilesLen, cutIconTilesLen, pasteIconTilesLen,
          renameIconTilesLen, plusIconTilesLen, trashIconTilesLen, infoIconTilesLen, backIconTilesLen };
    auto load = [&] (const unsigned int* tiles, u32 length)
    {
        u32 vramOffset = objVramManager->Alloc(length);
        dma_ntrCopy32(3, tiles, objVramManager->GetVramAddress(vramOffset), length);
        return vramOffset;
    };
    u32 selectorVramOffset = load(cheatSelectorTiles, cheatSelectorTilesLen);
    for (int i = 0; i < ITEM_COUNT; i++)
    {
        _items[i]->SetIconVramOffset(load(kTiles[i], kTilesLength[i]));
        _items[i]->SetSelectorVramOffset(selectorVramOffset);
    }
}

int FileMenuBottomSheetView::FindEntry(int row, int column) const
{
    for (int i = 0; i < ITEM_COUNT; i++)
    {
        if (kEntries[i].row == row && kEntries[i].column == column)
            return i;
    }
    return -1;
}

void FileMenuBottomSheetView::Update()
{
    int y = _position.y;
    _titleLabel->SetPosition(TITLE_X, y + TITLE_Y);
    int lastRow = 0;
    for (int i = 0; i < ITEM_COUNT; i++)
    {
        int x = ITEMS_X + kEntries[i].column * CELL_WIDTH;
        _items[i]->SetPosition(x, y + ROWS_Y + kEntries[i].row * ROW_SPACING);
        lastRow = std::max(lastRow, kEntries[i].row);
    }
    UpdateStates();
    _items[ITEM_MULTI_SELECT]->SetActive(_viewModel->IsMultiSelect());
    for (int i = 0; i < ITEM_COUNT; i++)
    {
        if (_items[i]->IsFocused() && i != _notedItem)
            UpdateNote(i);
    }
    _noteLabel->SetPosition(NOTE_X, y + ROWS_Y + (lastRow + 1) * ROW_SPACING + NOTE_DY);
    MenuItemView::UpdateSelector(_selector, _position, _items, ITEM_COUNT);
    BottomSheetView::Update();
}

void FileMenuBottomSheetView::Draw(GraphicsContext& graphicsContext)
{
    graphicsContext.SetClipArea(GetBounds());
    u32 oldPrio = graphicsContext.SetPriority(1);
    {
        auto back = _materialColorScheme->GetColor(md::sys::color::surfaceContainerLow);
        _titleLabel->SetBackgroundColor(back);
        _titleLabel->SetForegroundColor(_materialColorScheme->onSurface);
        _noteLabel->SetBackgroundColor(back);
        _noteLabel->SetForegroundColor(_materialColorScheme->onSurfaceVariant);
        MenuItemView::DrawSelector(_selector, graphicsContext, _position, *_items[0]);
        BottomSheetView::Draw(graphicsContext);
    }
    graphicsContext.SetPriority(oldPrio);
    graphicsContext.ResetClipArea();
}

bool FileMenuBottomSheetView::HandleInput(const InputProvider& inputProvider, FocusManager& focusManager)
{
    // SELECT opened the sheet and closes it again, as B does
    if (inputProvider.Triggered(InputKey::B) || inputProvider.Triggered(InputKey::Select))
    {
        _viewModel->Close();
        return true;
    }
    return false;
}

SharedPtr<View> FileMenuBottomSheetView::MoveFocus(const SharedPtr<View>& currentFocus,
    FocusMoveDirection direction, View* source)
{
    int idx = -1;
    for (int i = 0; i < ITEM_COUNT; i++)
    {
        if (currentFocus.GetPointer() == _items[i].GetPointer())
            idx = i;
    }
    if (idx < 0)
        return nullptr;

    int row = kEntries[idx].row;
    int column = kEntries[idx].column;
    int target = -1;
    switch (direction)
    {
        case FocusMoveDirection::Left:
        case FocusMoveDirection::Right:
            target = FindEntry(row, direction == FocusMoveDirection::Left ? 0 : 1);
            break;
        case FocusMoveDirection::Up:
            target = FindEntry(row - 1, column);
            if (target < 0)
                target = FindEntry(row - 1, 0);
            break;
        case FocusMoveDirection::Down:
            target = FindEntry(row + 1, column);
            if (target < 0)
                target = FindEntry(row + 1, 0);
            break;
    }
    return target >= 0 && target != idx ? _items[target] : nullptr;
}

void FileMenuBottomSheetView::Focus(FocusManager& focusManager)
{
    focusManager.Focus(_items[ITEM_MULTI_SELECT]);
}

void FileMenuBottomSheetView::Activate(int index)
{
    if (!IsEnabled(index))
        return;
    switch (index)
    {
        case ITEM_MULTI_SELECT: _viewModel->ToggleMultiSelect(); break;
        case ITEM_SELECT_ALL: _viewModel->MarkAll(); break;
        case ITEM_COPY: _viewModel->Copy(false); break;
        case ITEM_CUT: _viewModel->Copy(true); break;
        case ITEM_PASTE: _viewModel->Paste(); break;
        case ITEM_RENAME: _viewModel->Rename(); break;
        case ITEM_NEW_FOLDER: _viewModel->NewFolder(); break;
        case ITEM_DELETE: _viewModel->Delete(); break;
        case ITEM_INFO: _viewModel->Info(); break;
        case ITEM_CLEAR_MARKS: _viewModel->ClearMarks(); break;
    }
}

void FileMenuBottomSheetView::UpdateNote(int index)
{
    _notedItem = index;
    _noteLabel->SetText(kNotes[index]);
}

void FileMenuBottomSheetView::Close()
{
    _viewModel->Close();
}
