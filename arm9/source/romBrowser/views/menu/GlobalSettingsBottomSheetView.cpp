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
#include "themeIcon.h"
#include "listIcon.h"
#include "speedIcon.h"
#include "autoStartIcon.h"
#include "soundIcon.h"
#include "hiddenIcon.h"
#include "GlobalSettingsBottomSheetView.h"

// The same grid as the game menu (see MenuBottomSheetView.cpp).
#define TITLE_X             20
#define TITLE_Y             16
#define ITEMS_X             16
#define CELL_WIDTH          112
#define ROWS_Y              34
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

// In the order of GlobalSettingsBottomSheetView::Item.
static constexpr SettingsEntry kEntries[] =
{
    { "Theme", 0, 0 },
    { "Display", 0, 1 },
    { "Refresh", 1, 0 },
    { "Auto start", 1, 1 },
    { "Sounds", 2, 0 },
    { "Hidden", 2, 1 }
};

// The line under the grid explains the focused setting.
static const char* const kNotes[] =
{
    "Colours, layout and the background of the launcher.",
    "Brightness and how games are listed.",
    "Screen rate, a test. Hold SELECT while starting for 60 Hz.",
    "Starts the last game at power on. Hold B to skip it.",
    "Soft clicks when you move and press buttons.",
    "Shows the games you hid, so you can unhide them."
};

static const char* GetOnOff(bool on)
{
    return on ? "On" : "Off";
}

const char* GlobalSettingsBottomSheetView::GetStateText(int index) const
{
    if (index == ITEM_REFRESH_75HZ)
    {
        static const char* const kRates[] = { "60 Hz", "62 Hz", "66 Hz", "70 Hz", "75 Hz" };
        int level = _viewModel->GetRefreshLevel();
        return kRates[level >= 0 && level < FrameRate::kLevelCount ? level : 0];
    }
    return GetOnOff(GetToggle(index));
}

GlobalSettingsBottomSheetView::GlobalSettingsBottomSheetView(SharedPtr<GlobalSettingsViewModel> viewModel,
    const MaterialColorScheme* materialColorScheme, const IFontRepository* fontRepository)
    : _viewModel(std::move(viewModel))
    , _materialColorScheme(materialColorScheme)
{
    _titleLabel = Label2DView::CreateShared(128, 16, 25, fontRepository->GetFont(FontType::Medium11));
    _titleLabel->SetText("Settings");
    AddChildTail(_titleLabel.GetPointer());

    static_assert(std::size(kEntries) == ITEM_COUNT, "one entry per item");
    for (int i = 0; i < ITEM_COUNT; i++)
    {
        const char* stateText = IsToggle(i) ? GetStateText(i) : nullptr;
        _items[i] = MenuItemView::CreateShared(this, i, CELL_WIDTH, kEntries[i].name, stateText,
            kCompletedGreen, materialColorScheme, fontRepository);
        AddChildTail(_items[i].GetPointer());
    }

    _noteLabel = Label2DView::CreateShared(NOTE_WIDTH, 16, 64, fontRepository->GetFont(FontType::Medium7_5));
    _noteLabel->SetText(kNotes[ITEM_THEME]);
    _notedItem = ITEM_THEME;
    AddChildTail(_noteLabel.GetPointer());
}

void GlobalSettingsBottomSheetView::InitVram(const VramContext& vramContext)
{
    BottomSheetView::InitVram(vramContext);

    const auto objVramManager = vramContext.GetObjVramManager();
    if (!objVramManager)
        return;
    static const unsigned int* const kTiles[ITEM_COUNT] =
        { themeIconTiles, listIconTiles, speedIconTiles, autoStartIconTiles, soundIconTiles, hiddenIconTiles };
    static const u32 kTilesLength[ITEM_COUNT] =
        { themeIconTilesLen, listIconTilesLen, speedIconTilesLen, autoStartIconTilesLen, soundIconTilesLen, hiddenIconTilesLen };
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

int GlobalSettingsBottomSheetView::FindEntry(int row, int column) const
{
    for (int i = 0; i < ITEM_COUNT; i++)
    {
        if (kEntries[i].row == row && kEntries[i].column == column)
            return i;
    }
    return -1;
}

void GlobalSettingsBottomSheetView::Update()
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
    for (int i = 0; i < ITEM_COUNT; i++)
    {
        if (IsToggle(i))
            _items[i]->SetActive(GetToggle(i));
        if (_items[i]->IsFocused() && i != _notedItem)
            UpdateNote(i);
    }
    _noteLabel->SetPosition(NOTE_X, y + ROWS_Y + (lastRow + 1) * ROW_SPACING + NOTE_DY);
    MenuItemView::UpdateSelector(_selector, _position, _items, ITEM_COUNT);
    BottomSheetView::Update();
}

void GlobalSettingsBottomSheetView::Draw(GraphicsContext& graphicsContext)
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

bool GlobalSettingsBottomSheetView::HandleInput(const InputProvider& inputProvider, FocusManager& focusManager)
{
    // START opened the sheet and closes it again, as B does
    if (inputProvider.Triggered(InputKey::B) || inputProvider.Triggered(InputKey::Start))
    {
        _viewModel->Close();
        return true;
    }
    return false;
}

SharedPtr<View> GlobalSettingsBottomSheetView::MoveFocus(const SharedPtr<View>& currentFocus,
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

void GlobalSettingsBottomSheetView::Focus(FocusManager& focusManager)
{
    focusManager.Focus(_items[ITEM_THEME]);
}

void GlobalSettingsBottomSheetView::Activate(int index)
{
    switch (index)
    {
        case ITEM_THEME:
            _viewModel->GotoThemes();
            break;
        case ITEM_DISPLAY:
            _viewModel->ShowDisplaySettings();
            break;
        case ITEM_REFRESH_75HZ:
            _viewModel->CycleRefreshLevel();
            break;
        case ITEM_AUTO_START:
            _viewModel->ToggleAutoStart();
            break;
        case ITEM_KEY_SOUNDS:
            _viewModel->ToggleKeySounds();
            break;
        case ITEM_SHOW_HIDDEN:
            _viewModel->ToggleShowHiddenGames();
            break;
    }
    if (IsToggle(index))
        _items[index]->SetStateText(GetStateText(index));
}

bool GlobalSettingsBottomSheetView::IsToggle(int index) const
{
    return index >= ITEM_REFRESH_75HZ && index < ITEM_COUNT;
}

bool GlobalSettingsBottomSheetView::GetToggle(int index) const
{
    switch (index)
    {
        case ITEM_REFRESH_75HZ: return _viewModel->GetRefreshLevel() != 0;
        case ITEM_AUTO_START: return _viewModel->IsAutoStartEnabled();
        case ITEM_KEY_SOUNDS: return _viewModel->IsKeySoundsEnabled();
        case ITEM_SHOW_HIDDEN: return _viewModel->IsShowHiddenGamesEnabled();
        default: return false;
    }
}

void GlobalSettingsBottomSheetView::UpdateNote(int index)
{
    _notedItem = index;
    _noteLabel->SetText(kNotes[index]);
}

void GlobalSettingsBottomSheetView::Close()
{
    _viewModel->Close();
}
