#include "common.h"
#include <algorithm>
#include <cstdlib>
#include "gui/GraphicsContext.h"
#include "gui/VramContext.h"
#include "gui/IVramManager.h"
#include "hGridIcon.h"
#include "vGridIcon.h"
#include "bannerListIcon.h"
#include "listIcon.h"
#include "compactListIcon.h"
#include "sortNameAscendingIcon.h"
#include "sortNameDescendingIcon.h"
#include "brightness1Icon.h"
#include "brightness2Icon.h"
#include "brightness3Icon.h"
#include "brightness4Icon.h"
#include "recentIcon.h"
#include "gamesIcon.h"
#include "picturesIcon.h"
#include "musicIcon.h"
#include "moviesIcon.h"
#include "unknownIcon.h"
#include "coverflowIcon.h"
#include "themeIcon.h"
#include "hideEmptyFoldersIcon.h"
#include "render3DIcon.h"
#include "render2DIcon.h"
#include "../IRomBrowserController.h"
#include "gui/input/InputProvider.h"
#include "themes/material/MaterialColorScheme.h"
#include "themes/IFontRepository.h"
#include "DisplaySettingsBottomSheetView.h"

#define TITLE_LABEL_X       20
#define TITLE_LABEL_Y       16

#define THEME_BUTTON_X      212
#define THEME_BUTTON_Y      (TITLE_LABEL_Y - 7)

// Shares the title row with the theme button - the layout/sorting/brightness
// rows below already run edge to edge with no vertical room for a 4th row.
#define HIDE_EMPTY_FOLDERS_BUTTON_X     176
#define HIDE_EMPTY_FOLDERS_BUTTON_Y     (TITLE_LABEL_Y - 7)

#define LAYOUT_LABEL_X      20
#define LAYOUT_LABEL_Y      46

#define SORTING_LABEL_X     20
#define SORTING_LABEL_Y     78

#define BRIGHTNESS_LABEL_X  20
#define BRIGHTNESS_LABEL_Y  110

// the draw options share the sorting row, right of its two buttons
#define DRAW_LABEL_X        144
#define DRAW_LABEL_Y        SORTING_LABEL_Y
#define DRAW_OPTIONS_X      186
#define SORT_OPTIONS_X      70

#define FILTERS_LABEL_X     20
#define FILTERS_LABEL_Y     112

static RomBrowserLayout sRomBrowserDisplayModes[6] =
{
    [0] = RomBrowserLayout::HorizontalIconGrid,
    [1] = RomBrowserLayout::VerticalIconGrid,
    [2] = RomBrowserLayout::BannerList,
    [3] = RomBrowserLayout::SmallIconList,
    [4] = RomBrowserLayout::FileList,
    [5] = RomBrowserLayout::CoverFlow
};

static RomBrowserSortMode sRomBrowserSortModes[4] =
{
    [0] = RomBrowserSortMode::NameAscending,
    [1] = RomBrowserSortMode::NameDescending,
    [2] = RomBrowserSortMode::LastModified
};

DisplaySettingsBottomSheetView::DisplaySettingsBottomSheetView(
    DisplaySettingsViewModel* viewModel, const MaterialColorScheme* materialColorScheme,
    const IFontRepository* fontRepository)
    : _viewModel(viewModel)
    , _hasBacklightLevels(viewModel->HasBacklightLevels())
    , _titleLabel(Label2DView::CreateShared(128, 16, 25, fontRepository->GetFont(FontType::Medium11)))
    , _themeButton(IconButton2DView::CreateShared(
        IconButtonView::Type::Standard,
        IconButtonView::State::NoToggle,
        md::sys::color::inverseOnSurface,
        materialColorScheme))
    , _hideEmptyFoldersButton(IconButton2DView::CreateShared(
        IconButtonView::Type::Tonal,
        IconButtonView::State::ToggleUnselected,
        md::sys::color::surfaceContainerLow,
        materialColorScheme))
    , _layoutLabel(Label2DView::CreateShared(64, 16, 25, fontRepository->GetFont(FontType::Regular10)))
    , _sortingLabel(Label2DView::CreateShared(64, 16, 25, fontRepository->GetFont(FontType::Regular10)))
    , _brightnessLabel(Label2DView::CreateShared(64, 16, 25, fontRepository->GetFont(FontType::Regular10)))
    , _drawLabel(Label2DView::CreateShared(64, 16, 25, fontRepository->GetFont(FontType::Regular10)))
    , _materialColorScheme(materialColorScheme)
{
    _titleLabel->SetText(u"Display Settings");
    AddChildTail(_titleLabel.GetPointer());

    _themeButton->SetAction([] (IconButtonView*, void* arg)
    {
        ((DisplaySettingsBottomSheetView*)arg)->_viewModel->GotoSettingsScreen();
    }, this);
    AddChildTail(_themeButton.GetPointer());

    _hideEmptyFoldersButton->SetAction([] (IconButtonView*, void* arg)
    {
        auto self = (DisplaySettingsBottomSheetView*)arg;
        self->_viewModel->SetHideEmptyFolders(!self->_viewModel->GetHideEmptyFolders());
    }, this);
    AddChildTail(_hideEmptyFoldersButton.GetPointer());

    _layoutLabel->SetText(u"Layout");
    AddChildTail(_layoutLabel.GetPointer());
    _sortingLabel->SetText(u"Sorting");
    AddChildTail(_sortingLabel.GetPointer());
    // On a console without backlight levels (a DS Lite and a DSi have them) the brightness row is left out
    // rather than offering four buttons that do nothing (issue #27), which is
    // how the sheet looked before the row existed. The label and buttons are
    // still made, so the vram and layout code need no special case; they are
    // just never added to the sheet, and MoveFocus never moves down to them.
    _drawLabel->SetText(u"Draw");
    AddChildTail(_drawLabel.GetPointer());
    _brightnessLabel->SetText(u"Light");
    if (_hasBacklightLevels)
        AddChildTail(_brightnessLabel.GetPointer());

    for (auto& layoutOption : _layoutOptions)
    {
        layoutOption = CreateLayoutOptionIconButton();
        AddChildTail(layoutOption.GetPointer());
    }

    for (auto& sortOption : _sortOptions)
    {
        sortOption = CreateSortOptionIconButton();
        AddChildTail(sortOption.GetPointer());
    }

    for (auto& drawOption : _drawOptions)
    {
        drawOption = CreateDrawOptionIconButton();
        AddChildTail(drawOption.GetPointer());
    }

    for (auto& brightnessOption : _brightnessOptions)
    {
        brightnessOption = CreateBrightnessOptionIconButton();
        if (_hasBacklightLevels)
            AddChildTail(brightnessOption.GetPointer());
    }
}

SharedPtr<IconButton2DView> DisplaySettingsBottomSheetView::CreateLayoutOptionIconButton()
{
    auto layoutOption = IconButton2DView::CreateShared(
        IconButtonView::Type::Tonal,
        IconButtonView::State::ToggleUnselected,
        md::sys::color::surfaceContainerLow,
        _materialColorScheme
    );
    layoutOption->SetAction([] (IconButtonView* sender, void* arg)
    {
        auto self = reinterpret_cast<DisplaySettingsBottomSheetView*>(arg);
        for (u32 i = 0; i < self->_layoutOptions.size(); i++)
        {
            if (self->_layoutOptions[i].GetPointer() == sender)
            {
                self->_viewModel->SetRomBrowserDisplayMode(sRomBrowserDisplayModes[i]);
                break;
            }
        }
    }, this);
    return layoutOption;
}

SharedPtr<IconButton2DView> DisplaySettingsBottomSheetView::CreateSortOptionIconButton()
{
    auto sortOption = IconButton2DView::CreateShared(
        IconButtonView::Type::Tonal,
        IconButtonView::State::ToggleUnselected,
        md::sys::color::surfaceContainerLow,
        _materialColorScheme
    );
    sortOption->SetAction([] (IconButtonView* sender, void* arg)
    {
        auto self = reinterpret_cast<DisplaySettingsBottomSheetView*>(arg);
        for (u32 i = 0; i < self->_sortOptions.size(); i++)
        {
            if (self->_sortOptions[i].GetPointer() == sender)
            {
                self->_viewModel->SetRomBrowserSortMode(sRomBrowserSortModes[i]);
                break;
            }
        }
    }, this);
    return sortOption;
}

SharedPtr<IconButton2DView> DisplaySettingsBottomSheetView::CreateDrawOptionIconButton()
{
    auto drawOption = IconButton2DView::CreateShared(
        IconButtonView::Type::Tonal,
        IconButtonView::State::ToggleUnselected,
        md::sys::color::surfaceContainerLow,
        _materialColorScheme
    );
    drawOption->SetAction([] (IconButtonView* sender, void* arg)
    {
        auto self = reinterpret_cast<DisplaySettingsBottomSheetView*>(arg);
        self->_viewModel->SetList2D(sender == self->_drawOptions[1].GetPointer());
    }, this);
    return drawOption;
}

int DisplaySettingsBottomSheetView::GetSortRowX(int index)
{
    return index < 2 ? SORT_OPTIONS_X + index * 32 : DRAW_OPTIONS_X + (index - 2) * 32;
}

int DisplaySettingsBottomSheetView::NearestSortRowButton(int x)
{
    int best = 0;
    for (int i = 1; i < kSortRowCount; i++)
    {
        if (std::abs(GetSortRowX(i) - x) < std::abs(GetSortRowX(best) - x))
            best = i;
    }
    return best;
}

SharedPtr<IconButton2DView> DisplaySettingsBottomSheetView::CreateBrightnessOptionIconButton()
{
    auto brightnessOption = IconButton2DView::CreateShared(
        IconButtonView::Type::Tonal,
        IconButtonView::State::ToggleUnselected,
        md::sys::color::surfaceContainerLow,
        _materialColorScheme
    );
    brightnessOption->SetAction([] (IconButtonView* sender, void* arg)
    {
        auto self = reinterpret_cast<DisplaySettingsBottomSheetView*>(arg);
        for (u32 i = 0; i < self->_brightnessOptions.size(); i++)
        {
            if (self->_brightnessOptions[i].GetPointer() == sender)
            {
                self->_viewModel->SetBacklightLevel(i);
                break;
            }
        }
    }, this);
    return brightnessOption;
}

void DisplaySettingsBottomSheetView::InitVram(const VramContext& vramContext)
{
    BottomSheetView::InitVram(vramContext);

    const auto objVramManager = vramContext.GetObjVramManager();
    if (objVramManager)
    {
        _themeButton->SetIconVramOffset(LoadIcon(*objVramManager, themeIconTiles, themeIconTilesLen));
        _hideEmptyFoldersButton->SetIconVramOffset(LoadIcon(*objVramManager, hideEmptyFoldersIconTiles, hideEmptyFoldersIconTilesLen));

        // layout options
        _layoutOptions[0]->SetIconVramOffset(LoadIcon(*objVramManager, hGridIconTiles, hGridIconTilesLen));
        _layoutOptions[1]->SetIconVramOffset(LoadIcon(*objVramManager, vGridIconTiles, vGridIconTilesLen));
        _layoutOptions[2]->SetIconVramOffset(LoadIcon(*objVramManager, bannerListIconTiles, bannerListIconTilesLen));
        _layoutOptions[3]->SetIconVramOffset(LoadIcon(*objVramManager, listIconTiles, listIconTilesLen));
        _layoutOptions[4]->SetIconVramOffset(LoadIcon(*objVramManager, compactListIconTiles, compactListIconTilesLen));
        _layoutOptions[5]->SetIconVramOffset(LoadIcon(*objVramManager, coverflowIconTiles, coverflowIconTilesLen));

        // sort options
        _sortOptions[0]->SetIconVramOffset(LoadIcon(*objVramManager, sortNameAscendingIconTiles, sortNameAscendingIconTilesLen));
        _sortOptions[1]->SetIconVramOffset(LoadIcon(*objVramManager, sortNameDescendingIconTiles, sortNameDescendingIconTilesLen));

        // draw options
        _drawOptions[0]->SetIconVramOffset(LoadIcon(*objVramManager, render3DIconTiles, render3DIconTilesLen));
        _drawOptions[1]->SetIconVramOffset(LoadIcon(*objVramManager, render2DIconTiles, render2DIconTilesLen));

        // brightness options (DS Lite PMIC or DSi MCU backlight levels)
        _brightnessOptions[0]->SetIconVramOffset(LoadIcon(*objVramManager, brightness1IconTiles, brightness1IconTilesLen));
        _brightnessOptions[1]->SetIconVramOffset(LoadIcon(*objVramManager, brightness2IconTiles, brightness2IconTilesLen));
        _brightnessOptions[2]->SetIconVramOffset(LoadIcon(*objVramManager, brightness3IconTiles, brightness3IconTilesLen));
        _brightnessOptions[3]->SetIconVramOffset(LoadIcon(*objVramManager, brightness4IconTiles, brightness4IconTilesLen));
    }
}

void DisplaySettingsBottomSheetView::UpdateLabels()
{
    _titleLabel->SetPosition(TITLE_LABEL_X, _position.y + TITLE_LABEL_Y);
    _layoutLabel->SetPosition(LAYOUT_LABEL_X, _position.y + LAYOUT_LABEL_Y);
    _sortingLabel->SetPosition(SORTING_LABEL_X, _position.y + SORTING_LABEL_Y);
    _brightnessLabel->SetPosition(BRIGHTNESS_LABEL_X, _position.y + BRIGHTNESS_LABEL_Y);
    _drawLabel->SetPosition(DRAW_LABEL_X, _position.y + DRAW_LABEL_Y);
}

void DisplaySettingsBottomSheetView::Update()
{
    BottomSheetView::Update();
    _themeButton->SetPosition(THEME_BUTTON_X, _position.y + THEME_BUTTON_Y);
    _hideEmptyFoldersButton->SetPosition(HIDE_EMPTY_FOLDERS_BUTTON_X, _position.y + HIDE_EMPTY_FOLDERS_BUTTON_Y);
    _hideEmptyFoldersButton->SetState(_viewModel->GetHideEmptyFolders()
        ? IconButtonView::State::ToggleSelected
        : IconButtonView::State::ToggleUnselected);
    UpdateLabels();
    auto selectedDisplayMode = _viewModel->GetRomBrowserDisplayMode();
    // six layouts: they start further left than the other rows to fit
    int x = 58;
    u32 idx = 0;
    for (auto& layoutOption : _layoutOptions)
    {
        layoutOption->SetPosition(x, _position.y + 38);
        layoutOption->SetState(sRomBrowserDisplayModes[idx] == selectedDisplayMode
            ? IconButtonView::State::ToggleSelected
            : IconButtonView::State::ToggleUnselected);
        x += 32;
        idx++;
    }
    auto selectedSortMode = _viewModel->GetRomBrowserSortMode();
    x = 70;
    idx = 0;
    for (auto& sortOption : _sortOptions)
    {
        sortOption->SetPosition(x, _position.y + 70);
        sortOption->SetState(sRomBrowserSortModes[idx] == selectedSortMode
            ? IconButtonView::State::ToggleSelected
            : IconButtonView::State::ToggleUnselected);
        x += 32;
        idx++;
    }
    const bool list2D = _viewModel->GetList2D();
    idx = 0;
    for (auto& drawOption : _drawOptions)
    {
        drawOption->SetPosition(GetSortRowX(2 + idx), _position.y + 70);
        drawOption->SetState((idx == 1) == list2D
            ? IconButtonView::State::ToggleSelected
            : IconButtonView::State::ToggleUnselected);
        idx++;
    }
    // no option lights up while the level is -1 (firmware level untouched)
    int backlightLevel = _viewModel->GetBacklightLevel();
    x = 70;
    idx = 0;
    for (auto& brightnessOption : _brightnessOptions)
    {
        brightnessOption->SetPosition(x, _position.y + 102);
        brightnessOption->SetState((int)idx == backlightLevel
            ? IconButtonView::State::ToggleSelected
            : IconButtonView::State::ToggleUnselected);
        x += 32;
        idx++;
    }
}

void DisplaySettingsBottomSheetView::Draw(GraphicsContext& graphicsContext)
{
    graphicsContext.SetClipArea(GetBounds());
    u32 oldPrio = graphicsContext.SetPriority(1);
    {
        _titleLabel->SetBackgroundColor(_materialColorScheme->GetColor(md::sys::color::surfaceContainerLow));
        _titleLabel->SetForegroundColor(_materialColorScheme->onSurface);
        _layoutLabel->SetBackgroundColor(_materialColorScheme->GetColor(md::sys::color::surfaceContainerLow));
        _layoutLabel->SetForegroundColor(_materialColorScheme->onSurfaceVariant);
        _sortingLabel->SetBackgroundColor(_materialColorScheme->GetColor(md::sys::color::surfaceContainerLow));
        _sortingLabel->SetForegroundColor(_materialColorScheme->onSurfaceVariant);
        _brightnessLabel->SetBackgroundColor(_materialColorScheme->GetColor(md::sys::color::surfaceContainerLow));
        _brightnessLabel->SetForegroundColor(_materialColorScheme->onSurfaceVariant);
        _drawLabel->SetBackgroundColor(_materialColorScheme->GetColor(md::sys::color::surfaceContainerLow));
        _drawLabel->SetForegroundColor(_materialColorScheme->onSurfaceVariant);
        BottomSheetView::Draw(graphicsContext);
    }
    graphicsContext.SetPriority(oldPrio);
    graphicsContext.ResetClipArea();
}

bool DisplaySettingsBottomSheetView::HandleInput(
    const InputProvider& inputProvider, FocusManager& focusManager)
{
    if (inputProvider.Triggered(InputKey::B))
    {
        _viewModel->Close();
        return true;
    }
    return false;
}

SharedPtr<View> DisplaySettingsBottomSheetView::MoveFocus(const SharedPtr<View>& currentFocus,
    FocusMoveDirection direction, View* source)
{
    if (currentFocus.GetPointer() == _themeButton.GetPointer())
    {
        if (direction == FocusMoveDirection::Down)
        {
            return _layoutOptions[0];
        }
        else if (direction == FocusMoveDirection::Left)
        {
            return _hideEmptyFoldersButton;
        }
        else
        {
            return nullptr;
        }
    }

    if (currentFocus.GetPointer() == _hideEmptyFoldersButton.GetPointer())
    {
        if (direction == FocusMoveDirection::Down)
        {
            return _layoutOptions[0];
        }
        else if (direction == FocusMoveDirection::Right)
        {
            return _themeButton;
        }
        else
        {
            return nullptr;
        }
    }

    int idx = 0;
    for (auto& layoutOption : _layoutOptions)
    {
        if (currentFocus.GetPointer() == layoutOption.GetPointer())
        {
            if (direction == FocusMoveDirection::Left)
            {
                if (--idx < 0)
                    idx += _layoutOptions.size();
                return _layoutOptions[idx];
            }
            else if (direction == FocusMoveDirection::Right)
            {
                if (++idx >= (int)_layoutOptions.size())
                    idx = 0;
                return _layoutOptions[idx];
            }
            else if (direction == FocusMoveDirection::Up)
            {
                return _themeButton;
            }
            else //if (direction == FocusMoveDirection::Down)
            {
                return GetSortRowButton(NearestSortRowButton(58 + idx * 32));
            }
        }
        idx++;
    }
    for (idx = 0; idx < kSortRowCount; idx++)
    {
        if (currentFocus.GetPointer() != GetSortRowButton(idx).GetPointer())
            continue;
        if (direction == FocusMoveDirection::Left)
            return GetSortRowButton(idx == 0 ? kSortRowCount - 1 : idx - 1);
        if (direction == FocusMoveDirection::Right)
            return GetSortRowButton(idx == kSortRowCount - 1 ? 0 : idx + 1);
        if (direction == FocusMoveDirection::Up)
        {
            // the layout button straight above
            int layout = std::clamp((GetSortRowX(idx) - 58 + 16) / 32, 0, (int)_layoutOptions.size() - 1);
            return _layoutOptions[layout];
        }
        // nothing below the sorting row on a console without levels
        if (!_hasBacklightLevels)
            return nullptr;
        int level = std::clamp((GetSortRowX(idx) - 70 + 16) / 32, 0, (int)_brightnessOptions.size() - 1);
        return _brightnessOptions[level];
    }
    idx = 0;
    for (auto& brightnessOption : _brightnessOptions)
    {
        if (currentFocus.GetPointer() == brightnessOption.GetPointer())
        {
            if (direction == FocusMoveDirection::Left)
            {
                if (--idx < 0)
                    idx += _brightnessOptions.size();
                return _brightnessOptions[idx];
            }
            else if (direction == FocusMoveDirection::Right)
            {
                if (++idx >= (int)_brightnessOptions.size())
                    idx = 0;
                return _brightnessOptions[idx];
            }
            else if (direction == FocusMoveDirection::Up)
            {
                return GetSortRowButton(NearestSortRowButton(70 + idx * 32));
            }
        }
        idx++;
    }
    return nullptr;
}

void DisplaySettingsBottomSheetView::SetGraphics(
    const IconButton2DView::VramToken& iconButtonVramToken)
{
    _themeButton->SetGraphics(iconButtonVramToken);
    _hideEmptyFoldersButton->SetGraphics(iconButtonVramToken);
    for (auto& layoutOption : _layoutOptions)
    {
        layoutOption->SetGraphics(iconButtonVramToken);
    }
    for (auto& sortOption : _sortOptions)
    {
        sortOption->SetGraphics(iconButtonVramToken);
    }
    for (auto& drawOption : _drawOptions)
    {
        drawOption->SetGraphics(iconButtonVramToken);
    }
    for (auto& brightnessOption : _brightnessOptions)
    {
        brightnessOption->SetGraphics(iconButtonVramToken);
    }
}

void DisplaySettingsBottomSheetView::Focus(FocusManager& focusManager)
{
    // open on the layout in use, the option Update marks as selected
    u32 idx = _layoutOptions.size() - 1;
    while (idx > 0 && sRomBrowserDisplayModes[idx] != _viewModel->GetRomBrowserDisplayMode())
        idx--;
    focusManager.Focus(_layoutOptions[idx]);
}

void DisplaySettingsBottomSheetView::Close()
{
    _viewModel->Close();
}

u32 DisplaySettingsBottomSheetView::LoadIcon(IVramManager& vramManager,
    const unsigned int* tiles, u32 tilesLength) const
{
    u32 vramOffset = vramManager.Alloc(tilesLength);
    dma_ntrCopy32(3, tiles, vramManager.GetVramAddress(vramOffset), tilesLength);
    return vramOffset;
}