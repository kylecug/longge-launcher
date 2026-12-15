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
    { "75 Hz", 1, 0 }
};

static const char* GetOnOff(bool on)
{
    return on ? "On" : "Off";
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
        const char* stateText = i == ITEM_REFRESH_75HZ ? GetOnOff(_viewModel->IsRefresh75HzEnabled()) : nullptr;
        _items[i] = MenuItemView::CreateShared(this, i, CELL_WIDTH, kEntries[i].name, stateText,
            kCompletedGreen, materialColorScheme, fontRepository);
        AddChildTail(_items[i].GetPointer());
    }

    _noteLabel = Label2DView::CreateShared(NOTE_WIDTH, 16, 64, fontRepository->GetFont(FontType::Medium7_5));
    _noteLabel->SetText("75 Hz is a test. Hold SELECT while starting to turn it off.");
    AddChildTail(_noteLabel.GetPointer());
}

void GlobalSettingsBottomSheetView::InitVram(const VramContext& vramContext)
{
    BottomSheetView::InitVram(vramContext);

    const auto objVramManager = vramContext.GetObjVramManager();
    if (!objVramManager)
        return;
    static const unsigned int* const kTiles[ITEM_COUNT] = { themeIconTiles, listIconTiles, speedIconTiles };
    static const u32 kTilesLength[ITEM_COUNT] = { themeIconTilesLen, listIconTilesLen, speedIconTilesLen };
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
    _items[ITEM_REFRESH_75HZ]->SetActive(_viewModel->IsRefresh75HzEnabled());
    _noteLabel->SetPosition(NOTE_X, y + ROWS_Y + (lastRow + 1) * ROW_SPACING + NOTE_DY);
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
            _viewModel->ToggleRefresh75Hz();
            _items[ITEM_REFRESH_75HZ]->SetStateText(GetOnOff(_viewModel->IsRefresh75HzEnabled()));
            break;
    }
}

void GlobalSettingsBottomSheetView::Close()
{
    _viewModel->Close();
}
