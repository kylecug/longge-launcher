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
#include "romBrowser/viewModels/RomBrowserItemViewModel.h"
#include "romBrowser/viewModels/GlobalSettingsViewModel.h"
#include "romBrowser/viewModels/RecentsViewModel.h"
#include "romBrowser/viewModels/StatisticsViewModel.h"
#include "romBrowser/viewModels/SavePickerViewModel.h"
#include "romBrowser/viewModels/DeleteConfirmViewModel.h"
#include "romBrowser/viewModels/CheatsViewModel.h"
#include "cheats/CheatEntry.h"
#include "Version.h"
#include "services/settings/RomBrowserDisplaySettings.h"
#include "ClassicColors.h"
#include "gui/font/FallbackFont.h"
#include "App.h"
#include "gbaSlot/GbaTools.h"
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

    // both screens go to white, which the launcher starting again fades in from
    void FadeToWhite()
    {
        for (int i = 1; i <= 16; i++)
        {
            VBlank::Wait();
            *(vu16*)0x0400006C = (u16)(0x4000 | i);
            *(vu16*)0x0400106C = (u16)(0x4000 | i);
        }
    }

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
        if (gClassicNoAnimations)
            return target;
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
    // a file action or a tool for the cart in the GBA slot has the windows while it runs
    if (_controller->GetFileJob())
        return Popup::Job;
    if (_gbaAsk)
        return Popup::GbaLaunch;
    // the launch is being prepared (the card is read for the save, the cheats...): say so, the screen would look frozen
    if (_controller->GetStateMachine().GetCurrentState() == RomBrowserState::Launching)
        return Popup::Loading;
    switch (_controller->GetStateMachine().GetCurrentState())
    {
        case RomBrowserState::GlobalSettings: return Popup::Settings;
        case RomBrowserState::FileMenu: return Popup::Files;
        case RomBrowserState::Menu: return Popup::Game;
        case RomBrowserState::Recents: return Popup::Recents;
        case RomBrowserState::Favorites: return Popup::Favorites;
        case RomBrowserState::Statistics: return Popup::Statistics;
        case RomBrowserState::About: return Popup::About;
        case RomBrowserState::SavePicker: return Popup::Saves;
        case RomBrowserState::DeleteConfirm: return Popup::Delete;
        case RomBrowserState::GameInfo: return Popup::Cheats;
        default: return Popup::None;
    }
}

void ClassicBrowserView::ResetPopupModels()
{
    _menuViewModel.reset();
    _fileMenuViewModel.reset();
    _settingsViewModel.reset();
    _recentsViewModel.reset();
    _statisticsViewModel.reset();
    _savesViewModel.reset();
    _deleteViewModel.reset();
    _cheatsViewModel.Reset();
}

void ClassicBrowserView::OpenPopup(Popup popup)
{
    _popup = popup;
    _popupTab = 0;
    _popupSel = 0;
    _popupTop = 0;
    _popupSelFx = 0;
    ResetPopupModels();
    _winW = 208;
    switch (popup)
    {
        case Popup::Recents:
        case Popup::Favorites:
            _recentsViewModel = std::make_unique<RecentsViewModel>(_controller,
                popup == Popup::Recents ? GameListKind::Recents : GameListKind::Favorites);
            break;
        case Popup::Statistics:
            _statisticsViewModel = std::make_unique<StatisticsViewModel>(_controller);
            break;
        case Popup::Saves:
            _savesViewModel = std::make_unique<SavePickerViewModel>(_controller);
            _popupSel = _savesViewModel->GetInitialEntry();
            break;
        case Popup::Delete:
            _deleteViewModel = std::make_unique<DeleteConfirmViewModel>(_controller);
            _winW = 192;
            break;
        case Popup::GbaLaunch:
        case Popup::Loading:
            _winW = 192;
            break;
        case Popup::Cheats:
            _cheatsViewModel = SharedPtr<CheatsViewModel>::MakeShared(_controller->GetTriggerFileInfo(), _controller);
            _cheatsShownState = -1;
            break;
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
    if (popup == Popup::Delete)
        _popupSel = PopupEntryCount() - 1; // Cancel, the safe one
    else if (popup == Popup::GbaLaunch)
        _popupSel = 2; // Run
    _popupSelFx = _popupSel * _popupRowH * 16;
    if (popup == Popup::Settings && sReopenTab >= 0)
    {
        _popupTab = sReopenTab;
        _popupSel = sReopenSel;
        _popupSelFx = _popupSel * _popupRowH * 16;
        _popupAnim = 16;
        sReopenTab = -1;
    }
    _winH = popup == Popup::Loading ? 64 : 152;
    _winX = ((256 - _winW) / 2) & ~7;
    _winY = popup == Popup::Loading ? 64 : 24;
    if (popup == Popup::Job)
    {
        _jobGen = 0xFFFFFFFFu;
        LoadJobDialog();
    }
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
    switch (_popup)
    {
        case Popup::Recents: return "最近玩过";
        case Popup::Favorites: return "收藏夹";
        case Popup::Statistics: return "游玩统计";
        case Popup::About: return "关于";
        case Popup::Saves: return _savesViewModel && _savesViewModel->IsBackups() ? "存档备份" : "选择存档";
        case Popup::Delete: return "删除游戏？";
        case Popup::GbaLaunch: return "在 GBA 卡里运行？";
        case Popup::Loading: return "正在启动";
        case Popup::Cheats: return "金手指";
        case Popup::Job: return _jobTitle;
        default: return "设置";
    }
}

int ClassicBrowserView::PopupEntryCount() const
{
    switch (_popup)
    {
        case Popup::Settings:
            return _popupTab == 0 ? 10 : _popupTab == 1 ? (_controller->HasBacklightLevels() ? 5 : 4) : 11;
        case Popup::Files:
            return 10;
        case Popup::Game:
            return 13;
        case Popup::Recents:
        case Popup::Favorites:
            return _recentsViewModel ? std::max(1, (int)_recentsViewModel->GetItemCount()) : 1;
        case Popup::Statistics:
            return _statisticsViewModel ? 6 + (int)_statisticsViewModel->GetTopCount() : 0;
        case Popup::About:
            return 11;
        case Popup::Saves:
            return _savesViewModel ? (int)_savesViewModel->GetEntryCount() : 0;
        case Popup::Delete:
            return 5;
        case Popup::GbaLaunch:
            return 4;
        case Popup::Loading:
            return 2;
        case Popup::Job:
            return _jobKind == JobKind::Text ? 0 : _jobRowCount;
        case Popup::Cheats:
        {
            if (!_cheatsViewModel.IsValid() || _cheatsViewModel->GetState() != CheatsViewModel::State::DisplayCheats)
                return 1;
            u32 n = 0;
            _cheatsViewModel->GetCurrentCheatCategory()->GetSubEntries(n);
            return std::max(1, (int)n);
        }
        default:
            return 0;
    }
}

void ClassicBrowserView::GetPopupEntry(int index, Entry& e) const
{
    e.value[0] = 0;
    e.enabled = true;
    if (GetMorePopupEntry(index, e))
        return;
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
                case 8:
                    e.label = "动画";
                    StringUtil::Copy(e.value, OnOff(_controller->IsAnimEnabled()), sizeof(e.value));
                    break;
                case 9:
                    e.label = "动画速度";
                    e.enabled = _controller->IsAnimEnabled();
                    mini_snprintf(e.value, sizeof(e.value), "< %d >", _controller->GetAnimSpeed() + 1);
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
            const bool gba = vm.IsGbaSupported();
            e.enabled = gba;
            switch (index)
            {
                case 0:
                    e.label = "启动 GBA 卡";
                    StringUtil::Copy(e.value, !gba ? "没有卡槽" :
                        vm.GetGbaCartTitle() ? vm.GetGbaCartTitle() : "固件菜单", sizeof(e.value));
                    break;
                case 1:
                    e.label = "GBA 游戏画面";
                    mini_snprintf(e.value, sizeof(e.value), "< %s >", vm.IsGbaBottomScreen() ? "下屏" : "上屏");
                    break;
                case 2:
                    e.label = "GBA 背光亮度";
                    e.enabled = gba && _controller->HasBacklightLevels();
                    mini_snprintf(e.value, sizeof(e.value), "< %d >", _controller->GetGbaBacklight() + 1);
                    break;
                case 3:
                    e.label = "GBA 边框";
                    StringUtil::Copy(e.value, OnOff(_controller->GetGbaFlag(0)), sizeof(e.value));
                    break;
                case 4:
                    e.label = "边框上的信息";
                    e.enabled = gba && _controller->GetGbaFlag(0);
                    StringUtil::Copy(e.value, OnOff(_controller->GetGbaFlag(1)), sizeof(e.value));
                    break;
                case 5:
                    e.label = "启动前备份存档";
                    StringUtil::Copy(e.value, OnOff(_controller->GetGbaFlag(2)), sizeof(e.value));
                    break;
                case 6: e.label = "检查固件"; StringUtil::Copy(e.value, "▶", sizeof(e.value)); break;
                case 7: e.label = "备份闪存"; StringUtil::Copy(e.value, "▶", sizeof(e.value)); break;
                case 8: e.label = "升级固件"; StringUtil::Copy(e.value, "▶", sizeof(e.value)); break;
                case 9: e.label = "强制写入（救砖）"; StringUtil::Copy(e.value, "▶", sizeof(e.value)); break;
                case 10: e.label = "USB 连电脑"; StringUtil::Copy(e.value, "▶", sizeof(e.value)); break;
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
    if (delta == 0 && ActivateMorePopupEntry(index))
        return;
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
                case 8: _controller->SetAnimEnabled(!_controller->IsAnimEnabled()); break;
                case 9: _controller->SetAnimSpeed((_controller->GetAnimSpeed() + step + 5) % 5); break;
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
                    FadeToWhite();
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
            switch (index)
            {
                case 0:
                case 6: case 7: case 8: case 9: case 10:
                    if (delta == 0)
                    {
                        // the tool's windows come up in place of this one, which is back where it was when they go
                        sReopenTab = _popupTab;
                        sReopenSel = index;
                        _controller->GotoGbaTool(index == 0 ? 0 : index - 5);
                    }
                    break;
                case 1: vm.ToggleGbaScreen(); break;
                case 2: _controller->SetGbaBacklight((_controller->GetGbaBacklight() + step + 4) % 4); break;
                case 3: _controller->SetGbaFlag(0, !_controller->GetGbaFlag(0)); break;
                case 4: _controller->SetGbaFlag(1, !_controller->GetGbaFlag(1)); break;
                case 5: _controller->SetGbaFlag(2, !_controller->GetGbaFlag(2)); break;
            }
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
                FadeToWhite();
                gProcessManager.Goto<App>();
            }
            break;
        case Popup::Files: _controller->HideFileMenu(); break;
        case Popup::Game: _controller->HideMenu(); break;
        case Popup::Recents: case Popup::Favorites: if (_recentsViewModel) _recentsViewModel->Close(); break;
        case Popup::Statistics: if (_statisticsViewModel) _statisticsViewModel->Close(); break;
        case Popup::About: _controller->HideAbout(); break;
        case Popup::Saves: if (_savesViewModel) _savesViewModel->Close(); break;
        case Popup::Delete: if (_deleteViewModel) _deleteViewModel->Cancel(); break;
        case Popup::GbaLaunch: _gbaAsk = false; break;
        case Popup::Cheats: if (_cheatsViewModel.IsValid()) _cheatsViewModel->Close(); break;
        default: break;
    }
}

// ---------------------------------------------------------------- keys

void ClassicBrowserView::PopupMove(FocusMoveDirection direction)
{
    if (_popup == Popup::Job)
    {
        if (_jobKind == JobKind::Text)
            JobKeyboardMove(direction);
        else if ((_jobKind == JobKind::Confirm || _jobKind == JobKind::Choice) && _jobRowCount > _jobFirstButton)
        {
            // only the buttons are picked, not the lines of text above them
            const int first = _jobFirstButton, last = _jobRowCount - 1;
            if (direction == FocusMoveDirection::Up)
                _popupSel = _popupSel > first ? _popupSel - 1 : last;
            else if (direction == FocusMoveDirection::Down)
                _popupSel = _popupSel < last ? _popupSel + 1 : first;
            else
                return;
            KeySounds::Play(KeySounds::Sound::Move);
            _popupDrawn = Popup::None;
        }
        return;
    }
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
    if (_popup == Popup::Job)
        return JobInput(inputProvider);
    if (_popup == Popup::Cheats && _cheatsViewModel.IsValid())
    {
        if (inputProvider.Triggered(InputKey::B) && _cheatsViewModel->NavigateUp())
        {
            _popupSel = 0;
            _popupTop = 0;
            _popupSelFx = 0;
            _popupDrawn = Popup::None;
            return true;
        }
        if (inputProvider.Triggered(InputKey::X))
        {
            _cheatsViewModel->DisableAllCheats();
            _popupDrawn = Popup::None;
            return true;
        }
    }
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
        _paneDir = inputProvider.Triggered(InputKey::L) ? -1 : 1;
        _paneFrame = 0;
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

        // a filled box, a byte (two pixels) at a time: the window is drawn again on every frame the
        // selection moves, so this has to be quick or the repeat of a held key crawls
        void Rect(int x, int y, int w, int h, int color) const
        {
            int x1 = std::min(x + w, tw * 8);
            int y1 = std::min(y + h, th * 8);
            x = std::max(x, 0);
            y = std::max(y, 0);
            if (x >= x1 || y >= y1)
                return;
            const u8 pair = (u8)(color | (color << 4));
            for (int yy = y; yy < y1; yy++)
            {
                u8* row = tiles + (yy >> 3) * tw * 32 + (yy & 7) * 4;
                int xx = x;
                if (xx & 1)
                {
                    u8* b = row + (xx >> 3) * 32 + ((xx & 7) >> 1);
                    *b = (*b & 0x0F) | (color << 4);
                    xx++;
                }
                for (; xx + 1 < x1; xx += 2)
                    row[(xx >> 3) * 32 + ((xx & 7) >> 1)] = pair;
                if (xx < x1)
                {
                    u8* b = row + (xx >> 3) * 32 + ((xx & 7) >> 1);
                    *b = (*b & 0xF0) | color;
                }
            }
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

// ---------------------------------------------------------------- the keyboard of a job's window

namespace
{
    // ten keys a row, then Shift, Space, Delete, Cancel and OK (the stand-alone app's keyboard)
    const char* const kKbRows[2][4] =
    {
        { "1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm_.(" },
        { "!#$%&'@+=)", "QWERTYUIOP", "ASDFGHJKL~", "ZXCVBNM,;[" }
    };
    constexpr int kKbTop = 40;

    int KbColumns(int row) { return row < 4 ? 10 : 5; }

    void KbRect(int row, int col, int& x, int& y, int& w, int& h)
    {
        h = 15;
        if (row < 4)
        {
            x = 9 + col * 19;
            y = kKbTop + row * 16;
            w = 18;
        }
        else
        {
            x = 9 + col * 38;
            y = kKbTop + 4 * 16 + 4;
            w = 37;
        }
    }

    void KeyboardBody(const WinCanvas& canvas, classic::Coverage& cov, const nft2_header_t* font, int textY, int winW,
        const char* edit, int row, int col, bool shift, bool caret)
    {
        char16_t text[64];
        // the field, with the end of the text in view and a caret
        canvas.Rect(8, 19, winW - 16, 16, B_FRAME);
        canvas.Rect(9, 20, winW - 18, 14, B_BG);
        cov.Clear();
        classic::Utf8To16(edit, text, 64);
        int shown = classic::DrawFitEnd(cov, font, text, 0, textY, winW - 28);
        canvas.Text(12, 19, winW - 24, B_TEXT, false);
        if (caret)
            canvas.Rect(std::min(12 + shown + 1, winW - 12), 22, 1, 10, B_TEXT + 3);
        for (int r = 0; r < 5; r++)
        {
            for (int k = 0; k < KbColumns(r); k++)
            {
                int x, y, w, h;
                KbRect(r, k, x, y, w, h);
                const bool selected = r == row && k == col;
                if (selected)
                {
                    canvas.Rect(x, y, w, h, B_SEL);
                }
                else
                {
                    canvas.Rect(x, y, w, h, B_FRAME);
                    canvas.Rect(x + 1, y + 1, w - 2, h - 2, B_BG);
                }
                char label[8];
                if (r < 4)
                {
                    label[0] = kKbRows[shift ? 1 : 0][r][k];
                    label[1] = 0;
                }
                else
                {
                    static const char* const kSpecial[5] = { "大写", "空格", "删字", "取消", "好" };
                    StringUtil::Copy(label, k == 0 && shift ? "小写" : kSpecial[k], sizeof(label));
                }
                classic::Utf8To16(label, text, 64);
                const int tw = classic::Measure(font, text);
                cov.Clear();
                classic::Draw(cov, font, text, 0, textY);
                canvas.Text(x + (w - tw) / 2, y - 1, tw + 2, selected ? B_TEXT_SEL : B_TEXT, false);
            }
        }
    }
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
    const char* keys = "A 选择  B 关闭";
    if (_popup == Popup::Settings)
        keys = "L/R 分页  ←→ 修改  B 关闭";
    else if (_popup == Popup::Cheats)
        keys = "A 开关  X 全关  B 返回";
    else if (_popup == Popup::Statistics || _popup == Popup::About)
        keys = "B 关闭";
    else if (_popup == Popup::Loading)
        keys = "读卡中，不是卡住了";
    else if (_popup == Popup::Job)
    {
        switch (_jobKind)
        {
            case JobKind::Alert: keys = "A 确定"; break;
            case JobKind::Progress: keys = _jobCancellable ? "B 停止" : "进行中，请别断电或拔卡"; break;
            case JobKind::Text: keys = "B 删字  X 大小写  Y 取消  START 好"; break;
            case JobKind::Usb: keys = "B 关机"; break;
            default: keys = "A 选择  B 取消"; break;
        }
    }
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
    const bool selectable = _popup != Popup::Job || (_popupSel < _jobRowCount && _jobButton[_popupSel]);
    if (count > 0 && _popup != Popup::Loading && selectable && selY > bodyY - _popupRowH && selY < footY)
    {
        int y0 = std::max(selY, bodyY - 1), y1 = std::min(selY + _popupRowH - 1, footY - 1);
        for (int y = y0; y < y1; y++)
        {
            int inset = (y == selY || y == selY + _popupRowH - 2) ? 2 : (y == selY + 1 || y == selY + _popupRowH - 3 ? 1 : 0);
            int x0 = std::max(1, 4 + inset + _paneDx), x1 = std::min(_winW - 1, _winW - 4 - inset + _paneDx);
            if (x1 > x0)
                canvas.Rect(x0, y, x1 - x0, 1, y == selY ? B_SEL_LIGHT : B_SEL);
        }
    }
    if (_popup == Popup::Job && _jobKind == JobKind::Text)
    {
        KeyboardBody(canvas, cov, _barFont, textY, _winW, _jobEdit, _kbRow, _kbCol, _kbShift,
            (VBlank::GetFrames() / 30) & 1);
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
        canvas.Text(_paneDx, y - 1, _winW, base, three);
    }
    // the bar of a job that counts: under its two lines
    if (_popup == Popup::Job && _jobKind == JobKind::Progress)
    {
        const FileJob* job = _controller->GetFileJob();
        if (job && job->GetDialog().total)
        {
            const JobDialog& d = job->GetDialog();
            const int barX = 10, barW = _winW - 20, barY = bodyY + 2 * _popupRowH + 2;
            int fill = (int)((u64)d.done * (barW - 2) / d.total);
            canvas.Rect(barX, barY, barW, 8, B_FRAME);
            canvas.Rect(barX + 1, barY + 1, barW - 2, 6, B_BG);
            canvas.Rect(barX + 1, barY + 1, std::min(fill, barW - 2), 6, B_SEL);
        }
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
    if (wanted != Popup::None && wanted != _popup && (_popup == Popup::None || _popupAnim == 0))
        OpenPopup(wanted);
    if (_popup == Popup::None)
        return;
    const bool open = wanted == _popup;
    // the window's speed follows the animation speed (SuperFW's, 6 is the default: 3 and 4 steps a frame), or none at all
    static const u8 kAnimUnits[5] = { 2, 3, 6, 8, 12 };
    const int unit = kAnimUnits[std::min<int>(_controller->GetAnimSpeed(), 4)];
    const int stepIn = gClassicNoAnimations ? 16 : std::max(1, 3 * unit / 6);
    const int stepOut = gClassicNoAnimations ? 16 : std::max(1, 4 * unit / 6);
    if (open && _popupAnim < 16)
        _popupAnim = std::min(16, _popupAnim + stepIn);
    else if (!open && _popupAnim > 0)
        _popupAnim = std::max(0, _popupAnim - stepOut);
    if (!open && _popupAnim == 0)
    {
        _popup = Popup::None;
        ResetPopupModels();
        if (wanted != Popup::None)
            OpenPopup(wanted); // another window comes up once this one is down
        return;
    }
    // a new tab's rows slide in from the side (the firmware's pane slide: 48 px, 12 frames)
    if (_paneFrame >= 0)
    {
        int r = 12 - _paneFrame;
        _paneDx = _paneDir * 48 * r * r * r / (12 * 12 * 12);
        if (++_paneFrame > 12)
        {
            _paneFrame = -1;
            _paneDx = 0;
        }
        _popupDrawn = Popup::None;
    }
    const int target = _popupSel * _popupRowH * 16;
    if (_popupSelFx != target)
    {
        _popupSelFx = Glide(_popupSelFx, target);
        _popupDrawn = Popup::None;
    }
    if (_popup == Popup::Cheats && _cheatsViewModel.IsValid() && (int)_cheatsViewModel->GetState() != _cheatsShownState)
    {
        _cheatsShownState = (int)_cheatsViewModel->GetState();
        _popupDrawn = Popup::None;
    }
    // the dots of the loading window move
    if (_popup == Popup::Loading && (VBlank::GetFrames() % 20) == 0)
        _popupDrawn = Popup::None;
    if (_popup == Popup::Job && open)
        UpdateJobPopup();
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

// ---------------------------------------------------------------- the lists and pages of the old sheets

namespace
{
    void FileTitle(const char* fileName, char* out, int size)
    {
        StringUtil::Copy(out, fileName, size);
        char* dot = strrchr(out, '.');
        if (dot && dot != out)
            *dot = 0;
    }

    void PlayTimeText(u32 seconds, char* out, int size)
    {
        u32 minutes = seconds / 60;
        if (minutes >= 60)
            mini_snprintf(out, size, "%u 小时 %u 分", (unsigned)(minutes / 60), (unsigned)(minutes % 60));
        else
            mini_snprintf(out, size, "%u 分钟", (unsigned)minutes);
    }
}

bool ClassicBrowserView::GetMorePopupEntry(int index, Entry& e) const
{
    e.label = e.labelText;
    switch (_popup)
    {
        case Popup::Recents:
        case Popup::Favorites:
        {
            if (!_recentsViewModel || _recentsViewModel->GetItemCount() == 0)
            {
                e.label = _popup == Popup::Recents ? "还没有玩过的游戏" : "还没有收藏";
                e.enabled = false;
                return true;
            }
            const auto& entry = _recentsViewModel->GetItem(index);
            FileTitle(entry.fileName.GetString(), e.labelText, sizeof(e.labelText));
            if (entry.playSeconds >= 60)
            {
                u32 minutes = entry.playSeconds / 60;
                mini_snprintf(e.value, sizeof(e.value), "%uh%02um", (unsigned)(minutes / 60), (unsigned)(minutes % 60));
            }
            return true;
        }
        case Popup::Statistics:
        {
            if (!_statisticsViewModel)
                return true;
            auto& vm = *_statisticsViewModel;
            e.enabled = true;
            switch (index)
            {
                case 0: e.label = "这个文件夹的游戏"; mini_snprintf(e.value, sizeof(e.value), "%u", (unsigned)vm.GetFolderGameCount()); break;
                case 1: e.label = "玩过的游戏"; mini_snprintf(e.value, sizeof(e.value), "%u", (unsigned)vm.GetPlayedCount()); break;
                case 2: e.label = "收藏"; mini_snprintf(e.value, sizeof(e.value), "%u", (unsigned)vm.GetFavoriteCount()); break;
                case 3: e.label = "已通关"; mini_snprintf(e.value, sizeof(e.value), "%u", (unsigned)vm.GetCompletedCount()); break;
                case 4: e.label = "总游玩时间"; PlayTimeText(vm.GetTotalPlaySeconds(), e.value, sizeof(e.value)); break;
                case 5:
                    e.label = "最近玩的";
                    if (vm.GetPlayedCount())
                        FileTitle(vm.GetLastPlayed().fileName.GetString(), e.value, sizeof(e.value));
                    break;
                default:
                {
                    const auto& top = vm.GetTopEntry(index - 6);
                    char name[64];
                    FileTitle(top.fileName.GetString(), name, sizeof(name));
                    mini_snprintf(e.labelText, sizeof(e.labelText), "%d. %s", index - 5, name);
                    mini_snprintf(e.value, sizeof(e.value), "%u 次", (unsigned)top.launchCount);
                    break;
                }
            }
            return true;
        }
        case Popup::About:
        {
            static const char* const kKeys[][2] =
            {
                { "A", "打开 / 启动" }, { "B", "上一级 / 关闭" }, { "X", "收藏，按住：通关" },
                { "Y", "游戏菜单" }, { "L R", "切换页" }, { "SELECT", "文件操作" },
                { "SELECT+A", "随机启动一个游戏" }, { "START", "设置，按住：截图" },
            };
            if (index == 0)
            {
                e.label = "Pico Launcher";
                StringUtil::Copy(e.value, "LNH team", sizeof(e.value));
            }
            else if (index == 1)
            {
                e.label = "Longge 版";
                FormatLauncherVersion(e.value, sizeof(e.value), false);
            }
            else if (index == 2)
            {
                e.label = "界面与字体";
                StringUtil::Copy(e.value, "SuperFW / Fusion", sizeof(e.value));
            }
            else
            {
                e.label = kKeys[index - 3][0];
                StringUtil::Copy(e.value, kKeys[index - 3][1], sizeof(e.value));
            }
            return true;
        }
        case Popup::Saves:
        {
            if (!_savesViewModel)
                return true;
            _savesViewModel->FormatEntry(index, e.labelText, sizeof(e.labelText));
            _savesViewModel->FormatDate(index, e.value, sizeof(e.value));
            return true;
        }
        case Popup::Delete:
        {
            if (!_deleteViewModel)
                return true;
            switch (index)
            {
                case 0: StringUtil::Copy(e.labelText, _deleteViewModel->GetNameLine(), sizeof(e.labelText)); e.enabled = false; break;
                case 1: StringUtil::Copy(e.labelText, _deleteViewModel->GetDetailLine(), sizeof(e.labelText)); e.enabled = false; break;
                case 2: StringUtil::Copy(e.labelText, _deleteViewModel->GetDetailEndLine(), sizeof(e.labelText)); e.enabled = false; break;
                case 3: e.label = "删除"; break;
                case 4: e.label = "取消"; break;
            }
            return true;
        }
        case Popup::GbaLaunch:
            switch (index)
            {
                case 0: StringUtil::Copy(e.labelText, _gbaAskName, sizeof(e.labelText)); e.enabled = false; break;
                case 1:
                    e.label = _gbaAskNor ? "存在 GBA 卡的 NOR 闪存里" : "存在 GBA 卡的 SD 卡里";
                    e.enabled = false;
                    break;
                case 2: e.label = "运行"; break;
                case 3: e.label = "取消"; break;
            }
            return true;
        case Popup::Loading:
            if (index == 0)
            {
                const FileInfo& file = _controller->GetTriggerFileInfo();
                StringUtil::Copy(e.labelText, file.GetFileName(), sizeof(e.labelText));
            }
            else
            {
                static const char* const kDots[] = { "请稍候", "请稍候 .", "请稍候 . .", "请稍候 . . ." };
                e.label = kDots[(VBlank::GetFrames() / 20) & 3];
            }
            e.enabled = false;
            return true;
        case Popup::Job:
        {
            if (index >= _jobRowCount)
                return true;
            StringUtil::Copy(e.labelText, _jobRows[index], sizeof(e.labelText));
            e.enabled = _jobButton[index];
            if (_jobKind == JobKind::Progress)
            {
                // the window's own rows are filled with what the job reports now
                const FileJob* job = _controller->GetFileJob();
                if (job)
                {
                    const JobDialog& d = job->GetDialog();
                    if (index == 0)
                        StringUtil::Copy(e.labelText, d.name, sizeof(e.labelText));
                    else if (index == 1)
                    {
                        const u32 total = d.total;
                        const int percent = total ? (int)((u64)d.done * 100 / total) : 0;
                        if (total && d.items > 1)
                            mini_snprintf(e.labelText, sizeof(e.labelText), "第 %d / %d 项  %d%%", (int)d.item + 1, (int)d.items, percent);
                        else if (total)
                            mini_snprintf(e.labelText, sizeof(e.labelText), "%d%%", percent);
                        else
                        {
                            static const char* const kDots[] = { "请稍候", "请稍候 .", "请稍候 . .", "请稍候 . . ." };
                            StringUtil::Copy(e.labelText, kDots[(VBlank::GetFrames() / 20) & 3], sizeof(e.labelText));
                        }
                    }
                    else
                        e.labelText[0] = 0;
                }
            }
            return true;
        }
        case Popup::Cheats:
        {
            if (!_cheatsViewModel.IsValid())
                return true;
            auto state = _cheatsViewModel->GetState();
            if (state != CheatsViewModel::State::DisplayCheats)
            {
                e.label = state == CheatsViewModel::State::Loading ? "正在读取金手指…" : "这个游戏没有金手指";
                e.enabled = false;
                return true;
            }
            u32 n = 0;
            const CheatEntry* entries = _cheatsViewModel->GetCurrentCheatCategory()->GetSubEntries(n);
            if (n == 0 || index >= (int)n)
            {
                e.label = "（空）";
                e.enabled = false;
                return true;
            }
            const CheatEntry& entry = entries[index];
            StringUtil::Copy(e.labelText, entry.GetName() ? entry.GetName() : "", sizeof(e.labelText));
            if (entry.IsCheatCategory())
                StringUtil::Copy(e.value, "▶", sizeof(e.value));
            else
                StringUtil::Copy(e.value, entry.GetIsCheatActive() ? "开" : "关", sizeof(e.value));
            return true;
        }
        default:
            e.label = "";
            return false;
    }
}

bool ClassicBrowserView::ActivateMorePopupEntry(int index)
{
    switch (_popup)
    {
        case Popup::Recents:
        case Popup::Favorites:
            if (_recentsViewModel && _recentsViewModel->GetItemCount())
                _recentsViewModel->ActivateItem(index);
            return true;
        case Popup::Statistics:
        case Popup::About:
            return true;
        case Popup::Saves:
            if (_savesViewModel)
                _savesViewModel->ActivateEntry(index);
            return true;
        case Popup::Delete:
            if (_deleteViewModel)
            {
                if (index == 3)
                    _deleteViewModel->Confirm();
                else if (index == 4)
                    _deleteViewModel->Cancel();
            }
            return true;
        case Popup::Loading:
        case Popup::Job:
            return true;
        case Popup::GbaLaunch:
            if (index == 2)
            {
                // the firmware of the card opens it, with the NDS clock and name and the settings
                _gbaAsk = false;
                RomBrowserItemViewModel item(_controller);
                item.SetIndex(_selected);
                item.Activate();
            }
            else if (index == 3)
                _gbaAsk = false;
            return true;
        case Popup::Cheats:
            if (_cheatsViewModel.IsValid())
            {
                u32 before = 0;
                const CheatEntry* category = _cheatsViewModel->GetCurrentCheatCategory();
                _cheatsViewModel->ActivateItem(index);
                if (_cheatsViewModel->GetCurrentCheatCategory() != category)
                {
                    _popupSel = 0;
                    _popupTop = 0;
                    _popupSelFx = 0;
                }
                (void)before;
            }
            return true;
        default:
            return false;
    }
}


// ---------------------------------------------------------------- the windows of a job

void ClassicBrowserView::AddJobButton(const char* label)
{
    if (_jobRowCount >= 10)
        return;
    StringUtil::Copy(_jobRows[_jobRowCount], label, sizeof(_jobRows[0]));
    _jobButton[_jobRowCount++] = true;
}

// Adds the text as lines of the window's width, at most maxRows of them: a new line where the text has one,
// else at the last space that fits, else wherever the line is full.
void ClassicBrowserView::AddJobText(const char* text, int maxRows)
{
    const int limit = _winW - 20;
    int added = 0;
    const char* p = text;
    while (*p && added < maxRows && _jobRowCount < 10)
    {
        char line[96];
        int length = 0;
        int lastSpace = -1;
        const char* q = p;
        bool broke = false;
        while (*q && *q != '\n')
        {
            const u8 lead = (u8)*q;
            const int n = lead < 0x80 ? 1 : (lead & 0xE0) == 0xC0 ? 2 : (lead & 0xF0) == 0xE0 ? 3 : 4;
            if (length + n >= (int)sizeof(line))
            {
                broke = true;
                break;
            }
            memcpy(line + length, q, n);
            line[length + n] = 0;
            if (length > 0 && classic::Measure(_barFont, line) > limit)
            {
                broke = true;
                break;
            }
            length += n;
            q += n;
            if (lead == ' ')
                lastSpace = length;
        }
        if (broke && lastSpace > 0)
        {
            length = lastSpace - 1; // the space itself is dropped
            q = p + lastSpace;
        }
        line[length] = 0;
        StringUtil::Copy(_jobRows[_jobRowCount], line, sizeof(_jobRows[0]));
        _jobButton[_jobRowCount++] = false;
        added++;
        p = q;
        if (*p == '\n')
            p++;
        while (*p == ' ')
            p++;
    }
}

// Reads the dialog the job has up and lays the window out for it: rows of text, buttons, or the keyboard.
void ClassicBrowserView::LoadJobDialog()
{
    const FileJob* job = _controller->GetFileJob();
    if (!job)
        return;
    const JobDialog& d = job->GetDialog();
    const JobKind kind = d.kind;
    if (kind == JobKind::None)
        return;
    _jobGen = d.generation;
    _jobKind = kind;
    _jobRowCount = 0;
    _jobFirstButton = 0;
    _jobCancellable = false;
    _jobShownKey = 0;
    int selected = 0;
    _winW = kind == JobKind::Text ? 208 : 192;
    switch (kind)
    {
        case JobKind::Confirm:
            StringUtil::Copy(_jobTitle, d.title, sizeof(_jobTitle));
            AddJobText(d.text, 4);
            _jobFirstButton = _jobRowCount;
            AddJobButton(d.yes);
            AddJobButton(d.no);
            selected = d.danger ? _jobFirstButton + 1 : _jobFirstButton; // the safe one first for a dangerous question
            break;
        case JobKind::Choice:
            StringUtil::Copy(_jobTitle, d.title, sizeof(_jobTitle));
            AddJobText(d.text, 2);
            _jobFirstButton = _jobRowCount;
            for (int i = 0; i < d.labelCount && _jobRowCount < 9; i++)
                AddJobButton(d.labels[i]);
            selected = _jobFirstButton + std::clamp(d.initial, 0, std::max(0, d.labelCount - 1));
            break;
        case JobKind::Alert:
            StringUtil::Copy(_jobTitle, d.title, sizeof(_jobTitle));
            AddJobText(d.text, 5);
            _jobFirstButton = _jobRowCount;
            AddJobButton("确定");
            selected = _jobFirstButton;
            break;
        case JobKind::Progress:
            StringUtil::Copy(_jobTitle, d.operation, sizeof(_jobTitle));
            _jobCancellable = d.cancellable;
            // the name, the count and the bar's place: the first two are written as it goes (GetMorePopupEntry)
            for (int i = 0; i < 3; i++)
            {
                _jobRows[i][0] = 0;
                _jobButton[i] = false;
            }
            _jobRowCount = 3;
            break;
        case JobKind::Text:
            StringUtil::Copy(_jobTitle, d.title, sizeof(_jobTitle));
            StringUtil::Copy(_jobEdit, d.edit, sizeof(_jobEdit));
            _jobEditMax = d.editMax;
            _kbRow = 1;
            _kbCol = 0;
            _kbShift = false;
            break;
        case JobKind::Usb:
            StringUtil::Copy(_jobTitle, d.title, sizeof(_jobTitle));
            for (int i = 0; i < 6; i++)
            {
                _jobRows[i][0] = 0;
                _jobButton[i] = false;
            }
            _jobRowCount = 6;
            break;
        default:
            break;
    }
    // as tall as its rows, in the middle of the screen
    int height = kind == JobKind::Text ? 152 : (38 + _jobRowCount * _popupRowH + 7) & ~7;
    _winH = std::clamp(height, 64, 152);
    _winX = ((256 - _winW) / 2) & ~7;
    _winY = ((192 - _winH) / 2) & ~7;
    _popupSel = selected;
    _popupTop = 0;
    _popupSelFx = selected * _popupRowH * 16;
    _popupMapDirty = true;
    _popupDrawn = Popup::None;
    if (kind == JobKind::Usb)
        _jobShownKey = 0xFFFFFFFFu; // read at once
}

// Per frame: a new dialog is laid out, the progress and the USB lines are drawn again when they changed.
void ClassicBrowserView::UpdateJobPopup()
{
    FileJob* job = _controller->GetFileJob();
    if (!job)
        return;
    const JobDialog& d = job->GetDialog();
    const JobKind kind = d.kind;
    if (kind != JobKind::None && d.generation != _jobGen)
    {
        LoadJobDialog();
        return;
    }
    if (kind == JobKind::Progress)
    {
        const u32 total = d.total;
        // the percent, the item and the name's length: what shows
        u32 key = (total ? (u32)((u64)d.done * 100 / total) : 0) | ((u32)d.item << 8) | ((u32)strlen(d.name) << 16) | (total ? 1u << 24 : 0);
        if (!total)
            key |= (VBlank::GetFrames() / 20) << 25; // the dots move
        if (key != _jobShownKey)
        {
            _jobShownKey = key;
            _popupDrawn = Popup::None;
        }
    }
    else if (kind == JobKind::Usb)
    {
        const u32 tick = VBlank::GetFrames() / 30; // twice a second: the counts change all the time
        if (tick != _jobShownKey)
        {
            _jobShownKey = tick;
            GbaTools::UsbStatus status;
            GbaTools::ReadUsb(status);
            for (int i = 0; i < 6; i++)
                StringUtil::Copy(_jobRows[i], i < status.lineCount ? status.lines[i] : "", sizeof(_jobRows[0]));
            _popupDrawn = Popup::None;
        }
    }
    else if (kind == JobKind::Text)
    {
        const u32 tick = VBlank::GetFrames() / 30; // the caret blinks
        if (tick != _jobShownKey)
        {
            _jobShownKey = tick;
            _popupDrawn = Popup::None;
        }
    }
}

// Whether the dialog on show is the one the job has up now: an answer to an older one would land on the next.
bool ClassicBrowserView::JobCurrent(const FileJob* job) const
{
    const JobDialog& d = job->GetDialog();
    return d.kind == _jobKind && d.generation == _jobGen;
}

void ClassicBrowserView::JobKeyboardMove(FocusMoveDirection direction)
{
    const int oldRow = _kbRow, oldCol = _kbCol;
    switch (direction)
    {
        case FocusMoveDirection::Up: _kbRow = (_kbRow + 4) % 5; break;
        case FocusMoveDirection::Down: _kbRow = (_kbRow + 1) % 5; break;
        case FocusMoveDirection::Left: _kbCol = (_kbCol + KbColumns(_kbRow) - 1) % KbColumns(_kbRow); break;
        case FocusMoveDirection::Right: _kbCol = (_kbCol + 1) % KbColumns(_kbRow); break;
    }
    // between the long bottom keys and the rows above: keep the place
    if (_kbRow != oldRow)
    {
        if (oldRow == 4 && _kbRow != 4)
            _kbCol = _kbCol * 2;
        else if (_kbRow == 4 && oldRow != 4)
            _kbCol = _kbCol / 2;
    }
    _kbCol = std::min(_kbCol, KbColumns(_kbRow) - 1);
    if (_kbRow != oldRow || _kbCol != oldCol)
    {
        KeySounds::Play(KeySounds::Sound::Move);
        _popupDrawn = Popup::None;
    }
}

void ClassicBrowserView::JobKeyboardPress(FileJob* job, int row, int col)
{
    int length = (int)strlen(_jobEdit);
    if (row < 4)
    {
        if (length < _jobEditMax)
        {
            _jobEdit[length] = kKbRows[_kbShift ? 1 : 0][row][col];
            _jobEdit[length + 1] = 0;
            KeySounds::Play(KeySounds::Sound::Select);
        }
    }
    else if (col == 0)
    {
        _kbShift = !_kbShift;
        KeySounds::Play(KeySounds::Sound::Open);
    }
    else if (col == 1)
    {
        if (length < _jobEditMax)
        {
            _jobEdit[length] = ' ';
            _jobEdit[length + 1] = 0;
            KeySounds::Play(KeySounds::Sound::Select);
        }
    }
    else if (col == 2)
    {
        // one whole character, also a Chinese one
        while (length > 0 && ((u8)_jobEdit[length - 1] & 0xC0) == 0x80)
            length--;
        if (length > 0)
        {
            length--;
            KeySounds::Play(KeySounds::Sound::Back);
        }
        _jobEdit[length] = 0;
    }
    else if (col == 3)
    {
        job->Answer(0);
    }
    else
    {
        // no empty names
        const char* start = _jobEdit;
        while (*start == ' ')
            start++;
        if (!*start)
        {
            KeySounds::Play(KeySounds::Sound::Back);
        }
        else
        {
            job->SetEditText(_jobEdit);
            KeySounds::Play(KeySounds::Sound::Select);
            job->Answer(1);
        }
    }
    _popupDrawn = Popup::None;
}

void ClassicBrowserView::JobKeyboardTouch(const Point& touchPoint)
{
    FileJob* job = _controller->GetFileJob();
    if (!job || _jobKind != JobKind::Text || !JobCurrent(job))
        return;
    const int px = touchPoint.x - _winX, py = touchPoint.y - _winY;
    for (int r = 0; r < 5; r++)
    {
        for (int k = 0; k < KbColumns(r); k++)
        {
            int x, y, w, h;
            KbRect(r, k, x, y, w, h);
            if (px >= x - 1 && px < x + w + 1 && py >= y - 1 && py < y + h + 1)
            {
                _kbRow = r;
                _kbCol = k;
                JobKeyboardPress(job, r, k);
                return;
            }
        }
    }
}

bool ClassicBrowserView::JobInput(const InputProvider& in)
{
    FileJob* job = _controller->GetFileJob();
    if (!job || !JobCurrent(job))
        return true; // between two dialogs: the keys wait
    switch (_jobKind)
    {
        case JobKind::Confirm:
            if (in.Triggered(InputKey::B))
                job->Answer(0);
            else if (in.Triggered(InputKey::A))
            {
                KeySounds::Play(KeySounds::Sound::Select);
                job->Answer(_popupSel == _jobFirstButton ? 1 : 0);
            }
            break;
        case JobKind::Choice:
            if (in.Triggered(InputKey::B))
                job->Answer(-1);
            else if (in.Triggered(InputKey::A))
            {
                KeySounds::Play(KeySounds::Sound::Select);
                job->Answer(_popupSel - _jobFirstButton);
            }
            break;
        case JobKind::Alert:
            if (in.Triggered(InputKey::A) || in.Triggered(InputKey::B))
                job->Answer(0);
            break;
        case JobKind::Progress:
            if (_jobCancellable && in.Triggered(InputKey::B))
            {
                job->RequestCancel();
                KeySounds::Play(KeySounds::Sound::Back);
            }
            break;
        case JobKind::Usb:
            if (in.Triggered(InputKey::B))
                job->Answer(0); // the console switches off
            break;
        case JobKind::Text:
            if (in.Triggered(InputKey::A))
                JobKeyboardPress(job, _kbRow, _kbCol);
            else if (in.Triggered(InputKey::B))
                JobKeyboardPress(job, 4, 2); // delete
            else if (in.Triggered(InputKey::X))
                JobKeyboardPress(job, 4, 0); // case
            else if (in.Triggered(InputKey::Y))
                job->Answer(0);
            else if (in.Triggered(InputKey::Start))
                JobKeyboardPress(job, 4, 4); // OK
            break;
        default:
            break;
    }
    if (in.Triggered(InputKey::A) || in.Triggered(InputKey::B) || in.Triggered(InputKey::X) ||
        in.Triggered(InputKey::Y) || in.Triggered(InputKey::Start))
        _popupDrawn = Popup::None;
    return true;
}
