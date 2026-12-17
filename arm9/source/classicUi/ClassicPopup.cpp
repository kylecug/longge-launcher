#include "common.h"
#include <string.h>
#include <stdlib.h>
#include <algorithm>
#include <malloc.h>
#include <nds/arm9/cache.h>
#include <libtwl/dma/dmaNitro.h>
#include "core/mini-printf.h"
#include "gui/FrameRate.h"
#include "gui/KeySounds.h"
#include "gui/input/InputProvider.h"
#include "romBrowser/IRomBrowserController.h"
#include "romBrowser/FileInfo.h"
#include "romBrowser/viewModels/RomBrowserViewModel.h"
#include "core/StringUtil.h"
#include "romBrowser/RomBrowserStateMachine.h"
#include "romBrowser/viewModels/MenuViewModel.h"
#include "romBrowser/viewModels/FileMenuViewModel.h"
#include "romBrowser/viewModels/GlobalSettingsViewModel.h"
#include "services/settings/RomBrowserDisplaySettings.h"
#include "ClassicColors.h"
#include "gui/font/FallbackFont.h"
#include "App.h"
#include "ClassicBrowserView.h"

// The window: one 4bpp background (BG1, priority 0) in front of everything, its own tiles from
// 0x1C000 (tile 0 clear, the window from tile 1) and map at 0x6800. The bottom sheets use BG1
// too, with another map: the registers go back to theirs when the window is gone.
#define WIN_MAP_BASE        13
#define WIN_TILE_BASE       7
#define WIN_MAP             ((vu16*)(0x06000000 + WIN_MAP_BASE * 0x800))
#define WIN_TILES           ((u8*)(0x06000000 + WIN_TILE_BASE * 0x4000 + 32))
#define WIN_MAX_TILES       (26 * 19)
#define SHEET_BG1CNT        0x8801      // the bottom sheet's: 32x64, priority 1, map 8, tiles 0

#define R_BG1CNT            (*(vu16*)0x0400000A)
#define R_BG1HOFS           (*(vu16*)0x04000014)
#define R_BG1VOFS           (*(vu16*)0x04000016)
#define R_WIN0H             (*(vu16*)0x04000040)
#define R_WIN1H             (*(vu16*)0x04000042)
#define R_WIN0V             (*(vu16*)0x04000044)
#define R_WIN1V             (*(vu16*)0x04000046)
#define R_WININ             (*(vu16*)0x04000048)
#define R_WINOUT            (*(vu16*)0x0400004A)
#define R_BLDCNT            (*(vu16*)0x04000050)
#define R_BLDALPHA          (*(vu16*)0x04000052)
#define R_BLDY              (*(vu16*)0x04000054)

// banks: the strips (tabs, title, keys) and the body
#define BANK_STRIP          8
#define BANK_BODY           9
// strip colours
#define S_FG                1
#define S_TAB               2
#define S_EDGE              3
#define S_TEXT_FG           4           // 4 levels on the strip
#define S_TEXT_TAB          8           // 4 levels on the open tab
// body colours
#define B_BG                1
#define B_FRAME             2
#define B_SEL               3
#define B_SEL_LIGHT         4
#define B_TEXT              5           // 4 levels on the page
#define B_TEXT_SEL          9           // 4 levels on the selection
#define B_TEXT_OFF          13          // 3 levels, what is off

#define STRIP_H             16
#define BODY_PAD            3

namespace
{
    alignas(4) u8 sCov[256 * 16];

    // a setting that makes the browser read the folder again closes the window with the screen;
    // the new screen opens it again where it was
    int sReopenTab = -1;
    int sReopenSel = 0;
    // a new theme shows on the classic screen at once; the rest takes it when the launcher starts
    // again, as the settings close
    bool sThemeChanged = false;

    inline int Level4(int c) { return (c + 3) >> 2; }   // 1..15 to 1..4
    inline int Level3(int c) { return (c + 4) / 5; }    // 1..15 to 1..3

    const char* OnOff(bool on) { return on ? "开" : "关"; }

    int Glide(int value, int target)
    {
        int d = target - value;
        if (d == 0)
            return value;
        int step = d * 5 / 16;
        if (step > -16 && step < 16)
            step = d > 0 ? std::min(d, 16) : std::max(d, -16);
        return value + step;
    }
}

// ---------------------------------------------------------------- which window, what is in it

ClassicBrowserView::Popup ClassicBrowserView::WantedPopup() const
{
    switch (_controller->GetStateMachine().GetCurrentState())
    {
        case RomBrowserState::GlobalSettings: return Popup::Settings;
        case RomBrowserState::FileMenu: return Popup::Files;
        case RomBrowserState::Menu: return Popup::Game;
        default: return Popup::None;
    }
}

void ClassicBrowserView::OpenPopup(Popup popup)
{
    _popup = popup;
    _popupTab = 0;
    _popupSel = 0;
    _popupTop = 0;
    _popupSelFx = 0;
    _menuViewModel.reset();
    _fileMenuViewModel.reset();
    _settingsViewModel.reset();
    switch (popup)
    {
        case Popup::Settings:
            _settingsViewModel = std::make_unique<GlobalSettingsViewModel>(_controller);
            _winW = 208;
            break;
        case Popup::Files:
            _fileMenuViewModel = std::make_unique<FileMenuViewModel>(_controller);
            _winW = 176;
            break;
        case Popup::Game:
            _menuViewModel = std::make_unique<MenuViewModel>(_controller);
            _winW = 176;
            break;
        default:
            break;
    }
    if (popup == Popup::Settings && sReopenTab >= 0)
    {
        _popupTab = sReopenTab;
        _popupSel = sReopenSel;
        _popupSelFx = _popupSel * _popupRowH * 16;
        _popupAnim = 16;
        sReopenTab = -1;
    }
    _winH = 152;
    _winX = ((256 - _winW) / 2) & ~7;
    _winY = 24;
    if (!_win)
        _win = (u8*)memalign(32, WIN_MAX_TILES * 32);
    _popupMapDirty = true;
    _popupDrawn = Popup::None;
}

int ClassicBrowserView::PopupTabCount() const
{
    return _popup == Popup::Settings ? 3 : 1;
}

const char* ClassicBrowserView::PopupTabName(int tab) const
{
    static const char* const kTabs[] = { "界面", "系统", "GBA" };
    return kTabs[std::clamp(tab, 0, 2)];
}

const char* ClassicBrowserView::PopupTitle() const
{
    if (_popup == Popup::Files)
        return "文件";
    if (_popup == Popup::Game)
    {
        const FileInfo* item = _viewModel.IsValid() && _count > 0 ?
            &_viewModel->GetFileInfoManager().GetItem(_selected) : nullptr;
        return item ? item->GetFileName() : "菜单";
    }
    return "设置";
}

int ClassicBrowserView::PopupEntryCount() const
{
    switch (_popup)
    {
        case Popup::Settings:
            return _popupTab == 0 ? 8 : _popupTab == 1 ? (_controller->HasBacklightLevels() ? 5 : 4) : 2;
        case Popup::Files:
            return 10;
        case Popup::Game:
            return 13;
        default:
            return 0;
    }
}

void ClassicBrowserView::GetPopupEntry(int index, Entry& e) const
{
    e.value[0] = 0;
    e.enabled = true;
    if (_popup == Popup::Settings && _settingsViewModel)
    {
        auto& vm = *_settingsViewModel;
        const auto& display = _controller->GetRomBrowserDisplaySettings();
        if (_popupTab == 0)
        {
            switch (index)
            {
                case 0:
                    e.label = "主题颜色";
                    mini_snprintf(e.value, sizeof(e.value), "< %s >", classic::GetThemeName(classic::CurrentIndex()));
                    break;
                case 1:
                {
                    static const char* const kSort[] = { "名称 A-Z", "名称 Z-A", "最近修改" };
                    e.label = "排序";
                    mini_snprintf(e.value, sizeof(e.value), "< %s >", kSort[std::clamp((int)display.sortMode, 0, 2)]);
                    break;
                }
                case 2:
                    e.label = "隐藏空文件夹";
                    StringUtil::Copy(e.value, OnOff(display.hideEmptyFolders), sizeof(e.value));
                    break;
                case 3:
                    e.label = "显示隐藏的游戏";
                    StringUtil::Copy(e.value, OnOff(vm.IsShowHiddenGamesEnabled()), sizeof(e.value));
                    break;
                case 4:
                    e.label = "显示未知文件";
                    StringUtil::Copy(e.value, OnOff(vm.IsShowUnknownFilesEnabled()), sizeof(e.value));
                    break;
                case 5:
                    e.label = "按键音";
                    StringUtil::Copy(e.value, OnOff(vm.IsKeySoundsEnabled()), sizeof(e.value));
                    break;
                case 7:
                    e.label = "信息面板";
                    StringUtil::Copy(e.value, OnOff(_controller->IsInfoPanelEnabled()), sizeof(e.value));
                    break;
                case 6:
                    e.label = "字体大小";
                    mini_snprintf(e.value, sizeof(e.value), "< %dpx >", _controller->GetFontSize());
                    break;
            }
        }
        else if (_popupTab == 1)
        {
            switch (index)
            {
                case 0:
                {
                    static const char* const kRates[] = { "60 Hz", "62 Hz", "66 Hz", "70 Hz", "75 Hz" };
                    int level = std::clamp(vm.GetRefreshLevel(), 0, 4);
                    e.label = "刷新率";
                    mini_snprintf(e.value, sizeof(e.value), "< %s >", kRates[level]);
                    break;
                }
                case 1:
                    e.label = "开机自动启动";
                    StringUtil::Copy(e.value, OnOff(vm.IsAutoStartEnabled()), sizeof(e.value));
                    break;
                case 2:
                {
                    int minutes = vm.GetScreenSaverMinutes();
                    e.label = "屏幕保护";
                    if (minutes == 0)
                        StringUtil::Copy(e.value, "< 关 >", sizeof(e.value));
                    else
                        mini_snprintf(e.value, sizeof(e.value), "< %d 分钟 >", minutes);
                    break;
                }
                case 3:
                    e.label = "开机动画";
                    StringUtil::Copy(e.value, OnOff(vm.IsBootIntroEnabled()), sizeof(e.value));
                    break;
                case 4:
                    e.label = "背光亮度";
                    mini_snprintf(e.value, sizeof(e.value), "< %d >", _controller->GetBacklightLevel() + 1);
                    break;
            }
        }
        else
        {
            switch (index)
            {
                case 0:
                    e.label = "GBA 卡槽";
                    e.enabled = vm.IsGbaSupported();
                    StringUtil::Copy(e.value, !vm.IsGbaSupported() ? "没有卡槽" :
                        vm.GetGbaCartTitle() ? vm.GetGbaCartTitle() : "进入", sizeof(e.value));
                    break;
                case 1:
                    e.label = "GBA 游戏画面";
                    e.enabled = vm.IsGbaSupported();
                    mini_snprintf(e.value, sizeof(e.value), "< %s >", vm.IsGbaBottomScreen() ? "下屏" : "上屏");
                    break;
            }
        }
        return;
    }
    if (_popup == Popup::Files && _fileMenuViewModel)
    {
        auto& vm = *_fileMenuViewModel;
        static const char* const kLabels[] =
            { "多选", "全选", "复制", "剪切", "粘贴", "重命名", "新建文件夹", "删除", "信息", "取消标记" };
        e.label = kLabels[index];
        switch (index)
        {
            case 0: StringUtil::Copy(e.value, OnOff(vm.IsMultiSelect()), sizeof(e.value)); break;
            case 2: case 3: case 5: case 7: case 8:
                e.enabled = vm.GetTargetCount() != 0;
                break;
            case 4:
                e.enabled = vm.GetClipboardCount() != 0;
                if (e.enabled)
                    mini_snprintf(e.value, sizeof(e.value), "%d 项", (int)vm.GetClipboardCount());
                break;
            case 9:
                e.enabled = vm.GetMarkedCount() != 0;
                if (e.enabled)
                    mini_snprintf(e.value, sizeof(e.value), "%d 项", (int)vm.GetMarkedCount());
                break;
        }
        return;
    }
    if (_popup == Popup::Game && _menuViewModel)
    {
        auto& vm = *_menuViewModel;
        static const char* const kLanguages[] = { "日语", "英语", "法语", "德语", "意大利语", "西班牙语", "中文", "韩语" };
        switch (index)
        {
            case 0: e.label = "金手指"; e.enabled = vm.IsDsGame(); break;
            case 1:
                e.label = "新存档";
                e.enabled = vm.GetNewSaveSlot() != 0;
                if (e.enabled)
                    mini_snprintf(e.value, sizeof(e.value), "第 %d 个", (int)vm.GetNewSaveSlot());
                break;
            case 2:
            {
                e.label = "游戏语言";
                e.enabled = vm.CanPickGameLanguage();
                auto language = vm.GetGameLanguage();
                StringUtil::Copy(e.value, language == PLOAD_GAME_LANGUAGE_AUTO ? "跟随主机" :
                    kLanguages[std::clamp((int)language, 0, 7)], sizeof(e.value));
                break;
            }
            case 3: e.label = "存档备份"; e.enabled = vm.HasSaveBackups(); break;
            case 4: e.label = "说明书"; e.enabled = vm.HasManual(); break;
            case 5:
                e.label = "隐藏这个游戏";
                e.enabled = vm.CanHideSelected();
                StringUtil::Copy(e.value, OnOff(vm.IsSelectedHidden()), sizeof(e.value));
                break;
            case 6: e.label = "删除游戏"; e.enabled = vm.CanDeleteSelected(); break;
            case 7: e.label = "最近玩过"; break;
            case 8: e.label = "收藏夹"; break;
            case 9: e.label = "游玩统计"; break;
            case 10:
                e.label = "只看收藏";
                StringUtil::Copy(e.value, OnOff(vm.IsFavoritesFilterEnabled()), sizeof(e.value));
                break;
            case 11:
                e.label = "只看已通关";
                StringUtil::Copy(e.value, OnOff(vm.IsCompletedFilterEnabled()), sizeof(e.value));
                break;
            case 12: e.label = "关于"; break;
        }
    }
}

void ClassicBrowserView::ActivatePopupEntry(int index, int delta)
{
    Entry e;
    GetPopupEntry(index, e);
    if (!e.enabled)
        return;
    if (_popup == Popup::Settings && _settingsViewModel)
    {
        auto& vm = *_settingsViewModel;
        const int step = delta < 0 ? -1 : 1;
        if (_popupTab == 0 && index >= 1 && index <= 4)
        {
            sReopenTab = _popupTab;
            sReopenSel = index;
        }
        if (_popupTab == 0)
        {
            switch (index)
            {
                case 0:
                    _controller->SetClassicTheme((classic::CurrentIndex() + step + classic::kThemeCount) % classic::kThemeCount);
                    _palettesSet = false;
                    _pageKey = 0xFFFFFFFF;
                    sThemeChanged = true;
                    break;
                case 1:
                {
                    auto display = _controller->GetRomBrowserDisplaySettings();
                    display.sortMode = (RomBrowserSortMode)(((int)display.sortMode + step + 3) % 3);
                    _controller->SetRomBrowserDisplaySettings(display);
                    break;
                }
                case 2:
                {
                    auto display = _controller->GetRomBrowserDisplaySettings();
                    display.hideEmptyFolders = !display.hideEmptyFolders;
                    _controller->SetRomBrowserDisplaySettings(display);
                    break;
                }
                case 3: vm.ToggleShowHiddenGames(); break;
                case 4: vm.ToggleShowUnknownFiles(); break;
                case 5: vm.ToggleKeySounds(); break;
                case 7:
                    sReopenTab = 0;
                    sReopenSel = 7;
                    _controller->SetInfoPanelEnabled(!_controller->IsInfoPanelEnabled());
                    break;
                case 6:
                {
                    // the next size of those in /_pico/fonts; the launcher starts again with it
                    int sizes[8];
                    int count = fallbackFont_listSizes(sizes, 8);
                    if (count < 2)
                        break;
                    int current = 0;
                    for (int i = 0; i < count; i++)
                        if (sizes[i] == _controller->GetFontSize())
                            current = i;
                    _controller->SetFontSize(sizes[(current + step + count) % count]);
                    sReopenTab = 0;
                    sReopenSel = 6;
                    gProcessManager.Goto<App>();
                    break;
                }
            }
        }
        else if (_popupTab == 1)
        {
            switch (index)
            {
                case 0:
                    _controller->SetRefreshLevel((vm.GetRefreshLevel() + step + FrameRate::kLevelCount) % FrameRate::kLevelCount);
                    break;
                case 1: vm.ToggleAutoStart(); break;
                case 2: vm.CycleScreenSaver(); break;
                case 3: vm.ToggleBootIntro(); break;
                case 4: _controller->SetBacklightLevel((_controller->GetBacklightLevel() + step + 4) % 4); break;
            }
        }
        else
        {
            if (index == 0 && delta == 0)
                vm.GotoGbaSlot();
            else if (index == 1)
                vm.ToggleGbaScreen();
        }
        return;
    }
    if (delta != 0)
        return; // the file and game menus only act on A
    if (_popup == Popup::Files && _fileMenuViewModel)
    {
        auto& vm = *_fileMenuViewModel;
        switch (index)
        {
            case 0: vm.ToggleMultiSelect(); break;
            case 1: vm.MarkAll(); break;
            case 2: vm.Copy(false); break;
            case 3: vm.Copy(true); break;
            case 4: vm.Paste(); break;
            case 5: vm.Rename(); break;
            case 6: vm.NewFolder(); break;
            case 7: vm.Delete(); break;
            case 8: vm.Info(); break;
            case 9: vm.ClearMarks(); break;
        }
        return;
    }
    if (_popup == Popup::Game && _menuViewModel)
    {
        auto& vm = *_menuViewModel;
        switch (index)
        {
            case 0: vm.ShowCheats(); break;
            case 1: vm.StartNewSave(); break;
            case 2: vm.PickNextGameLanguage(); break;
            case 3: vm.ShowSaveBackups(); break;
            case 4: vm.OpenManual(); break;
            case 5: vm.ToggleHiddenOfSelected(); break;
            case 6: vm.RequestDeleteSelected(); break;
            case 7: vm.ShowRecents(); break;
            case 8: vm.ShowFavorites(); break;
            case 9: vm.ShowStatistics(); break;
            case 10: vm.ToggleFavoritesFilter(); break;
            case 11: vm.ToggleCompletedFilter(); break;
            case 12: vm.ShowAbout(); break;
        }
    }
}

void ClassicBrowserView::ClosePopup()
{
    switch (_popup)
    {
        case Popup::Settings:
            _controller->HideGlobalSettings();
            if (sThemeChanged)
            {
                sThemeChanged = false;
                _controller->SetFontSize(_controller->GetFontSize()); // saves the settings now
                gProcessManager.Goto<App>();
            }
            break;
        case Popup::Files: _controller->HideFileMenu(); break;
        case Popup::Game: _controller->HideMenu(); break;
        default: break;
    }
}

// ---------------------------------------------------------------- keys

void ClassicBrowserView::PopupMove(FocusMoveDirection direction)
{
    const int count = PopupEntryCount();
    if (count == 0)
        return;
    switch (direction)
    {
        case FocusMoveDirection::Up:
            _popupSel = (_popupSel + count - 1) % count;
            KeySounds::Play(KeySounds::Sound::Move);
            break;
        case FocusMoveDirection::Down:
            _popupSel = (_popupSel + 1) % count;
            KeySounds::Play(KeySounds::Sound::Move);
            break;
        case FocusMoveDirection::Left:
        case FocusMoveDirection::Right:
            if (_popup == Popup::Settings)
            {
                ActivatePopupEntry(_popupSel, direction == FocusMoveDirection::Left ? -1 : 1);
                KeySounds::Play(KeySounds::Sound::Move);
            }
            break;
    }
    _popupDrawn = Popup::None;
}

bool ClassicBrowserView::PopupInput(const InputProvider& inputProvider)
{
    if (inputProvider.Triggered(InputKey::B) ||
        (_popup == Popup::Settings && inputProvider.Triggered(InputKey::Start)) ||
        (_popup == Popup::Files && inputProvider.Triggered(InputKey::Select)) ||
        (_popup == Popup::Game && inputProvider.Triggered(InputKey::Y)))
    {
        ClosePopup();
        return true;
    }
    if (inputProvider.Triggered(InputKey::A))
    {
        ActivatePopupEntry(_popupSel, 0);
        _popupDrawn = Popup::None;
        return true;
    }
    if (PopupTabCount() > 1 && (inputProvider.Triggered(InputKey::L) || inputProvider.Triggered(InputKey::R)))
    {
        int tabs = PopupTabCount();
        _popupTab = (_popupTab + (inputProvider.Triggered(InputKey::L) ? tabs - 1 : 1)) % tabs;
        _popupSel = 0;
        _popupTop = 0;
        _popupSelFx = 0;
        _popupDrawn = Popup::None;
        KeySounds::Play(KeySounds::Sound::Open);
        return true;
    }
    return true; // the window keeps the keys while it is up
}

// ---------------------------------------------------------------- drawing

namespace
{
    struct WinCanvas
    {
        u8* tiles;
        int tw;     // width in tiles
        int th;

        void Pixel(int x, int y, int color) const
        {
            if (x < 0 || y < 0 || x >= tw * 8 || y >= th * 8)
                return;
            u8* b = tiles + ((y >> 3) * tw + (x >> 3)) * 32 + (y & 7) * 4 + ((x & 7) >> 1);
            if (x & 1)
                *b = (*b & 0x0F) | (color << 4);
            else
                *b = (*b & 0xF0) | color;
        }

        void Rect(int x, int y, int w, int h, int color) const
        {
            for (int yy = y; yy < y + h; yy++)
                for (int xx = x; xx < x + w; xx++)
                    Pixel(xx, yy, color);
        }

        // the coverage strip at (x, y): level4 or level3 of the colour ramp starting at base
        void Text(int x0, int y, int width, int base, bool three) const
        {
            for (int ty = 0; ty < 16; ty++)
                for (int x = 0; x < width && x < 256; x++)
                {
                    int c = sCov[ty * 256 + x];
                    if (c)
                        Pixel(x0 + x, y + ty, base + (three ? Level3(c) : Level4(c)) - 1);
                }
        }
    };
}

void ClassicBrowserView::DrawPopup()
{
    if (!_win)
        return;
    const int tw = _winW / 8, th = _winH / 8;
    WinCanvas canvas { _win, tw, th };
    memset(_win, 0, tw * th * 32);
    classic::Coverage cov { sCov, 256, 16 };
    const int textY = (16 - classic::LineHeight(_barFont)) / 2;
    char16_t text[64];

    // body: the page colour in a frame with rounded corners
    canvas.Rect(0, 0, _winW, _winH, B_BG);
    for (int y = 0; y < _winH; y++)
    {
        int inset = y == 0 || y == _winH - 1 ? 2 : (y == 1 || y == _winH - 2 ? 1 : 0);
        for (int x = 0; x < inset; x++)
        {
            canvas.Pixel(x, y, 0);
            canvas.Pixel(_winW - 1 - x, y, 0);
        }
    }

    // the top strip: tabs, or the title
    canvas.Rect(0, 0, _winW, STRIP_H, S_FG);
    canvas.Rect(0, STRIP_H - 1, _winW, 1, S_EDGE);
    for (int x = 0; x < 2; x++)
    {
        canvas.Pixel(x, 0, 0);
        canvas.Pixel(_winW - 1 - x, 0, 0);
    }
    canvas.Pixel(0, 1, 0);
    canvas.Pixel(_winW - 1, 1, 0);
    cov.Clear();
    if (PopupTabCount() > 1)
    {
        int x = 4;
        for (int i = 0; i < PopupTabCount(); i++)
        {
            classic::Utf8To16(PopupTabName(i), text, 64);
            int width = classic::Measure(_barFont, text) + 12;
            if (i == _popupTab)
            {
                canvas.Rect(x + 1, 2, width - 2, 1, S_TAB);
                canvas.Rect(x, 3, width, STRIP_H - 3, S_TAB);
                classic::Coverage one { sCov, 256, 16 };
                one.Clear();
                classic::Draw(one, _barFont, text, 0, textY);
                canvas.Text(x + 6, 0, width, S_TEXT_TAB, false);
                cov.Clear();
            }
            else
            {
                cov.Clear();
                classic::Draw(cov, _barFont, text, 0, textY);
                canvas.Text(x + 6, 0, width, S_TEXT_FG, false);
            }
            x += width + 2;
        }
    }
    else
    {
        classic::Utf8To16(PopupTitle(), text, 64);
        int w = classic::Measure(_barFont, text);
        if (w > _winW - 12)
        {
            classic::DrawFit(cov, _barFont, text, 6, textY, _winW - 12);
            canvas.Text(0, 0, _winW, S_TEXT_FG, false);
        }
        else
        {
            classic::Draw(cov, _barFont, text, 0, textY);
            canvas.Text((_winW - w) / 2, 0, w + 2, S_TEXT_FG, false);
        }
    }

    // the bottom strip: the keys
    const int footY = _winH - STRIP_H;
    canvas.Rect(0, footY, _winW, STRIP_H, S_FG);
    canvas.Rect(0, footY, _winW, 1, S_EDGE);
    for (int x = 0; x < 2; x++)
    {
        canvas.Pixel(x, _winH - 1, 0);
        canvas.Pixel(_winW - 1 - x, _winH - 1, 0);
    }
    canvas.Pixel(0, _winH - 2, 0);
    canvas.Pixel(_winW - 1, _winH - 2, 0);
    cov.Clear();
    const char* keys = _popup == Popup::Settings ? "L/R 分页  ←→ 修改  B 关闭" : "A 选择  B 关闭";
    classic::Utf8To16(keys, text, 64);
    int kw = classic::Measure(_barFont, text);
    classic::Draw(cov, _barFont, text, 0, textY);
    canvas.Text(std::max(4, (_winW - kw) / 2), footY, std::min(kw + 2, _winW - 8), S_TEXT_FG, false);

    // the rows, with the selection gliding under them
    const int bodyY = STRIP_H + BODY_PAD;
    const int rows = (footY - BODY_PAD - bodyY) / _popupRowH;
    const int count = PopupEntryCount();
    if (_popupSel < _popupTop)
        _popupTop = _popupSel;
    if (_popupSel >= _popupTop + rows)
        _popupTop = _popupSel - rows + 1;
    const int selY = bodyY + (_popupSelFx >> 4) - _popupTop * _popupRowH;
    if (count > 0 && selY > bodyY - _popupRowH && selY < footY)
    {
        int y0 = std::max(selY, bodyY - 1), y1 = std::min(selY + _popupRowH - 1, footY - 1);
        for (int y = y0; y < y1; y++)
        {
            int inset = (y == selY || y == selY + _popupRowH - 2) ? 2 : (y == selY + 1 || y == selY + _popupRowH - 3 ? 1 : 0);
            canvas.Rect(4 + inset, y, _winW - 8 - inset * 2, 1, y == selY ? B_SEL_LIGHT : B_SEL);
        }
    }
    for (int i = 0; i < rows && _popupTop + i < count; i++)
    {
        const int index = _popupTop + i;
        Entry e;
        GetPopupEntry(index, e);
        const int y = bodyY + i * _popupRowH;
        const bool selected = index == _popupSel;
        const int base = !e.enabled ? B_TEXT_OFF : (selected ? B_TEXT_SEL : B_TEXT);
        const bool three = !e.enabled;
        cov.Clear();
        classic::Utf8To16(e.label, text, 64);
        classic::Draw(cov, _barFont, text, 10, textY);
        if (e.value[0])
        {
            classic::Utf8To16(e.value, text, 64);
            int vw = classic::Measure(_barFont, text);
            classic::Draw(cov, _barFont, text, _winW - 10 - vw, textY);
        }
        // the coverage is 16 lines; the row is 15
        canvas.Text(0, y - 1, _winW, base, three);
    }
    // the scroll bar of a long menu
    if (count > rows)
    {
        int track = rows * _popupRowH;
        int thumb = std::max(6, track * rows / count);
        int ty = bodyY + (track - thumb) * _popupTop / (count - rows);
        canvas.Rect(_winW - 4, bodyY, 2, track, B_FRAME);
        canvas.Rect(_winW - 4, ty, 2, thumb, B_SEL);
    }
    // the frame
    canvas.Rect(0, STRIP_H, 1, footY - STRIP_H, B_FRAME);
    canvas.Rect(_winW - 1, STRIP_H, 1, footY - STRIP_H, B_FRAME);

    DC_FlushRange(_win, tw * th * 32);
    _popupUpload = true;
}

void ClassicBrowserView::UpdatePopup()
{
    Popup wanted = WantedPopup();
    if (sReopenTab >= 0 && wanted == Popup::None && _popup == Popup::None &&
        _controller->GetStateMachine().GetCurrentState() == RomBrowserState::Browser && _viewModel.IsValid())
    {
        _controller->ShowGlobalSettings();
        wanted = WantedPopup();
    }
    if (wanted != Popup::None && wanted != _popup)
        OpenPopup(wanted);
    if (_popup == Popup::None)
        return;
    const bool open = wanted == _popup;
    if (open && _popupAnim < 16)
        _popupAnim = std::min(16, _popupAnim + 3);
    else if (!open && _popupAnim > 0)
        _popupAnim = std::max(0, _popupAnim - 4);
    if (!open && _popupAnim == 0)
    {
        _popup = Popup::None;
        _menuViewModel.reset();
        _fileMenuViewModel.reset();
        _settingsViewModel.reset();
        return;
    }
    const int target = _popupSel * _popupRowH * 16;
    if (_popupSelFx != target)
    {
        _popupSelFx = Glide(_popupSelFx, target);
        _popupDrawn = Popup::None;
    }
    if (_popupDrawn != _popup || _palettesSet == false)
    {
        DrawPopup();
        _popupDrawn = _popup;
    }
}

void ClassicBrowserView::PopupRegisters()
{
    const auto& t = classic::Current();
    if (_popup == Popup::None)
    {
        R_BG1CNT = SHEET_BG1CNT;
        return;
    }
    if (_popupMapDirty)
    {
        for (int i = 0; i < 32 * 32; i++)
            WIN_MAP[i] = 0;
        const int tw = _winW / 8, th = _winH / 8;
        for (int ty = 0; ty < th; ty++)
        {
            int bank = (ty < 2 || ty >= th - 2) ? BANK_STRIP : BANK_BODY;
            for (int tx = 0; tx < tw; tx++)
                WIN_MAP[(_winY / 8 + ty) * 32 + _winX / 8 + tx] = (u16)((1 + ty * tw + tx) | (bank << 12));
        }
        *(vu32*)(0x06000000 + WIN_TILE_BASE * 0x4000) = 0; // tile 0, clear
        for (int i = 1; i < 8; i++)
            ((vu32*)(0x06000000 + WIN_TILE_BASE * 0x4000))[i] = 0;
        _popupMapDirty = false;
    }
    if (_popupUpload)
    {
        dma_ntrCopy32(3, _win, WIN_TILES, (_winW / 8) * (_winH / 8) * 32);
        _popupUpload = false;
    }

    vu16* pal = (vu16*)0x05000000;
    vu16* strip = pal + BANK_STRIP * 16;
    vu16* body = pal + BANK_BODY * 16;
    strip[S_FG] = t.fg;
    strip[S_TAB] = t.bg;
    strip[S_EDGE] = classic::Mix(t.fg, classic::kBlack, 3);
    for (int i = 0; i < 4; i++)
    {
        strip[S_TEXT_FG + i] = classic::Mix(t.fg, t.ft, (i + 1) * 4);
        strip[S_TEXT_TAB + i] = classic::Mix(t.bg, t.ft, (i + 1) * 4);
    }
    body[B_BG] = t.bg;
    body[B_FRAME] = t.fg;
    body[B_SEL] = t.hi;
    body[B_SEL_LIGHT] = classic::Mix(t.hi, classic::kWhite, 5);
    for (int i = 0; i < 4; i++)
    {
        body[B_TEXT + i] = classic::Mix(t.bg, t.ft, (i + 1) * 4);
        body[B_TEXT_SEL + i] = classic::Mix(t.hi, t.ft, (i + 1) * 4);
    }
    for (int i = 0; i < 3; i++)
        body[B_TEXT_OFF + i] = classic::Mix(t.bg, t.sh, (i + 1) * 16 / 3);

    // the window comes up from below; the page behind it darkens
    int e = _popupAnim * 256 / 16;
    int inv = 256 - e;
    int eased = 256 - (inv * inv / 256) * inv / 256;
    int dy = (192 - _winY) * (256 - eased) / 256;
    R_BG1CNT = (u16)(0 | (WIN_TILE_BASE << 2) | (WIN_MAP_BASE << 8));
    R_BG1HOFS = 0;
    R_BG1VOFS = (u16)(-dy);
    int top = std::min(191, _winY + dy);
    int bottom = std::min(192, _winY + _winH + dy);
    R_WIN0H = (u16)((_winX << 8) | (_winX + _winW));
    R_WIN0V = (u16)((top << 8) | bottom);
    // window 1 is the list now; outside both, everything but the list and the window
    R_WIN1H = (0 << 8) | 255;
    R_WIN1V = (u16)((kListTop << 8) | kListBottom);
    R_WININ = 0x001F | (0x003D << 8);
    R_WINOUT = 0x003C | 0x0020;
    R_BLDCNT = 0x00C0 | 0x0001 | 0x0008 | 0x0010 | 0x0020;
    R_BLDY = 7 * eased / 256;
}
