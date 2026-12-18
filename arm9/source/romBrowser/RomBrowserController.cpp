#include "common.h"
#include "classicUi/ClassicColors.h"
#include "gui/Render2D.h"
#include <array>
#include <nds/system.h>
#include "picoLoaderBootstrap.h"
#include "PicoLoaderProcess.h"
#include "settings/SettingsProcess.h"
#include "gbaSlot/GbaSlotProcess.h"
#include "probe/DebugProbe.h"
#include "FileType/ExtensionFileTypeProvider.h"
#include "FileType/FileType.h"
#include "FileType/Nds/NdsRomHeader.h"
#include "FileType/Nds/NdsFileType.h"
#include "core/Environment.h"
#include "SdFolderFactory.h"
#include "services/settings/IAppSettingsService.h"
#include "cheats/UsrCheatRepositoryFactory.h"
#include "cheats/EmptyCheatRepository.h"
#include "cheats/PicoLoaderCheatDataFactory.h"
#include "services/gamedata/IGameDataService.h"
#include "bgm/IBgmService.h"
#include "core/mini-printf.h"
#include "rtcIpc.h"
#include "backlightIpc.h"
#include "SaveFileName.h"
#include "SaveSlotIndex.h"
#include "gui/FrameRate.h"
#include "gui/KeySounds.h"
#include "BootKeys.h"
#include "RomBrowserController.h"
#include "viewer/ViewerProcess.h"
#include "fat/Directory.h"
#include "fileOps/FileOps.h"
#include "fileOps/GbaVolume.h"
#include "gbaSlot/GbaNor.h"
#include "FileType/Nor/NorFileType.h"
#include "fileOps/FileJob.h"
#include "services/launchLog/LaunchLog.h"
#include "gbaSlot/GbaTools.h"
#include "services/process/ProcessManager.h"

RomBrowserController::RomBrowserController(
    IAppSettingsService* appSettingsService, IGameDataService* gameDataService,
    IBgmService* bgmService, TaskQueueBase* ioTaskQueue, TaskQueueBase* bgTaskQueue)
    : _appSettingsService(appSettingsService)
    , _gameDataService(gameDataService)
    , _bgmService(bgmService)
    , _ioTaskQueue(ioTaskQueue), _bgTaskQueue(bgTaskQueue)
    , _fileTypeProvider(appSettingsService->GetAppSettings())
{
    // restore the user's backlight level at boot (harmless to re-apply when
    // this process is re-entered from the settings screen)
    int backlightLevel = appSettingsService->GetAppSettings().backlightLevel;
    if (backlightLevel >= 0)
        backlight_setLevel(backlightLevel);
}

void RomBrowserController::NavigateToPath(const TCHAR* name)
{
    if (_page == BrowserPage::GbaSd && !strchr(name, ':'))
    {
        // the Supercard's card is never the default drive (the launcher's own files are read
        // from the DS card by paths without a drive), so its folders are always named in full
        TCHAR full[256];
        if (!strcmp(name, ".."))
        {
            StringUtil::Copy(full, _cwdPath, sizeof(full) / sizeof(TCHAR));
            TCHAR* slash = strrchr(full, '/');
            if (slash && slash > full + 4)
                *slash = 0;
            else
                StringUtil::Copy(full, "gba:/", sizeof(full) / sizeof(TCHAR));
        }
        else
            path_join(full, sizeof(full) / sizeof(TCHAR), _cwdPath, name);
        StringUtil::Copy(_navigatePath, full, sizeof(_navigatePath) / sizeof(_navigatePath[0]));
    }
    else
        StringUtil::Copy(_navigatePath, name, sizeof(_navigatePath) / sizeof(_navigatePath[0]));
    _stateMachine.Fire(RomBrowserStateTrigger::Navigate);
}

void RomBrowserController::UpdateDebugProbe()
{
    auto& p = gDebugProbe;
    p.frame++;
    p.state = (s32)_stateMachine.GetCurrentState();
    p.page = (s32)_page;
    p.marked = (s32)GetMarkedCount();
    strlcpy(p.path, _cwdPath, sizeof(p.path));
    if (_romBrowserViewModel.IsValid())
    {
        p.count = (s32)_romBrowserViewModel->GetFileInfoManager().GetItemCount();
        p.selectedIndex = _romBrowserViewModel->GetSelectedItem();
        const FileInfo* selected = GetSelectedItem();
        strlcpy(p.selected, selected ? selected->GetFileName() : "", sizeof(p.selected));
    }
    else
    {
        p.count = -1;
        p.selectedIndex = -1;
        p.selected[0] = 0;
    }
    debugProbe_flush();
}

// Where the time goes between A and the loader, in frames (at the rate the launcher runs): written to the log once, right
// before the loader starts, so a slow start can be looked at on the console (_pico/launcher.log).
static u32 sLaunchFrameA, sLaunchFrameChecked, sLaunchFrameBegin;

void RomBrowserController::LaunchFile(const FileInfo& fileInfo, const char* gameCode)
{
    sLaunchFrameA = VBlank::GetFrames();
    {
        // what was opened, for the test tools
        auto& p = gDebugProbe;
        p.launches++;
        strlcpy(p.lastLaunch, _cwdPath, sizeof(p.lastLaunch));
        strlcat(p.lastLaunch, "|", sizeof(p.lastLaunch));
        strlcat(p.lastLaunch, fileInfo.GetFileName(), sizeof(p.lastLaunch));
        debugProbe_flush();
    }
    if (_page == BrowserPage::Favorites)
    {
        // a favorite is opened in its own folder, where saves, covers and the rest are
        // found: the list jumps to the folder and lands on the game
        TCHAR fullPath[256];
        strlcpy(fullPath, "fat:/", sizeof(fullPath) / sizeof(TCHAR));
        strlcat(fullPath, fileInfo.GetFileName(), sizeof(fullPath) / sizeof(TCHAR));
        _pagePaths[(int)BrowserPage::Favorites][0] = 0;
        _page = BrowserPage::NdsSd;
        NavigateToPath(fullPath);
        return;
    }
    if (_page == BrowserPage::GbaNor)
    {
        // the GBA slot page starts it: the firmware finds the game in its NOR by this name
        TCHAR gamePath[300];
        strlcpy(gamePath, "nor:", sizeof(gamePath) / sizeof(TCHAR));
        strlcat(gamePath, fileInfo.GetFileName(), sizeof(gamePath) / sizeof(TCHAR));
        _appSettingsService->GetAppSettings().gbaGame = gamePath;
        SaveAppSettingsAsync();
        BeginGbaLaunch();
        return;
    }
    if (_page == BrowserPage::GbaSd)
    {
        // whatever is picked on the Supercard's card runs in its firmware (a game, a text, a picture):
        // the slot job hands the path over, with the clock
        TCHAR gamePath[300];
        path_join(gamePath, sizeof(gamePath) / sizeof(TCHAR), _cwdPath, fileInfo.GetFileName());
        _appSettingsService->GetAppSettings().gbaGame = gamePath;
        SaveAppSettingsAsync();
        BeginGbaLaunch();
        return;
    }
    // a file shown only because "Unknown" is on: nothing opens it, the SELECT menu manages it
    if (fileInfo.GetFileType()->GetClassification() == FileTypeClassification::Unknown)
        return;
    _triggerFileInfo = FileInfo(fileInfo);
    StringUtil::Copy(_triggerGameCode, gameCode ? gameCode : "",
        sizeof(_triggerGameCode) / sizeof(_triggerGameCode[0]));
    if (_triggerFileInfo.GetFileType()->UsesLoaderSave())
    {
        // the picker must list every save, and the ones noted when the folder was read
        // can miss some when its saves folder couldn't be read to the end
        if (_triggerFileInfo.AreSaveSlotsIncomplete())
            _triggerFileInfo.AddSaveSlots(FindSaveSlotsOnCard(_triggerFileInfo.GetFileName()));
        if (_triggerFileInfo.GetSaveSlots() & ~1u)
        {
            _savePickerForBackups = false;
            _stateMachine.Fire(RomBrowserStateTrigger::ShowSavePicker);
            return;
        }
    }
    LaunchSaveSlot(0);
}

void RomBrowserController::LaunchSaveSlot(u32 saveSlot)
{
    _launchSaveSlot = saveSlot;
    _stateMachine.Fire(RomBrowserStateTrigger::Launch);
}

void RomBrowserController::HideSavePicker()
{
    _stateMachine.Fire(RomBrowserStateTrigger::HideSavePicker);
}

bool RomBrowserController::SelectedHasSaveSlots() const
{
    const FileInfo* game = GetSelectedGame();
    return game && game->GetFileType()->UsesLoaderSave();
}

u32 RomBrowserController::FindNewSaveSlotOfSelected() const
{
    if (!SelectedHasSaveSlots())
        return 0;
    const FileInfo* game = GetSelectedGame();
    u16 saveSlots = game->GetSaveSlots();
    // the free one must really be free, as with the save picker's "+ New save"
    if (game->AreSaveSlotsIncomplete())
        saveSlots |= FindSaveSlotsOnCard(game->GetFileName());
    for (u32 slot = 1; slot <= IGameDataService::kMaxSaveSlot; slot++)
    {
        if (!(saveSlots & (1 << slot)))
            return slot;
    }
    return 0;
}

void RomBrowserController::LaunchSelectedOnSaveSlot(u32 saveSlot)
{
    const FileInfo* game = GetSelectedGame();
    if (!game)
        return;
    _triggerFileInfo = FileInfo(*game);
    const char* gameCode = FindGameCode(_romBrowserViewModel->GetSelectedItem());
    StringUtil::Copy(_triggerGameCode, gameCode ? gameCode : "",
        sizeof(_triggerGameCode) / sizeof(_triggerGameCode[0]));
    LaunchSaveSlot(saveSlot);
}

PicoLoaderGameLanguage RomBrowserController::GetGameLanguageOfSelected() const
{
    const auto* entry = _gameDataService->GetEntry(GetSelectedGame()->GetFileName());
    return entry ? (PicoLoaderGameLanguage)entry->gameLanguage : PLOAD_GAME_LANGUAGE_AUTO;
}

// the languages Pico Loader accepts for the region the game code ends in
// (NdsLoader::GetSupportedLanguagesByRegion)
u32 RomBrowserController::GetGameLanguageMaskOfSelected() const
{
    const char* gameCode = FindGameCode(_romBrowserViewModel->GetSelectedItem());
    if (!_loaderSetsGameLanguage || !gameCode)
        return 0;
    switch (gameCode[3])
    {
        case 'A':
        case 'O':
            return 0xFF; // sold in every region: any
        case 'J':
            return 0x01; // Japanese
        case 'E':
        case 'T':
            return 0x26; // English, French and Spanish
        case 'U':
            return 0x02; // English
        case 'C':
            return 0x40; // Chinese
        case 'K':
            return 0x80; // Korean
        default:
            return 0x3E; // English, French, German, Italian and Spanish
    }
}

void RomBrowserController::SetGameLanguageOfSelected(PicoLoaderGameLanguage gameLanguage)
{
    const char* gameCode = FindGameCode(_romBrowserViewModel->GetSelectedItem());
    if (_gameDataService->SetGameLanguage(GetSelectedGame()->GetFileName(), gameLanguage, gameCode))
        _gameDataService->SaveAsync(_ioTaskQueue);
}

const FileInfo* RomBrowserController::GetSelectedGame() const
{
    if (!_romBrowserViewModel.IsValid())
        return nullptr;
    int selectedItem = _romBrowserViewModel->GetSelectedItem();
    if (selectedItem < 0)
        return nullptr;
    const auto& item = _romBrowserViewModel->GetFileInfoManager().GetItem(selectedItem);
    return item.GetFileType()->GetClassification() == FileTypeClassification::Game ? &item : nullptr;
}

const char* RomBrowserController::FindGameCode(int index) const
{
    auto& fileInfoManager = _romBrowserViewModel->GetFileInfoManager();
    if (!fileInfoManager.IsFileInfoLoaded(index))
        return nullptr;
    const auto* info = fileInfoManager.GetInternalFileInfo(index);
    return info ? info->GetGameCode() : nullptr;
}

void RomBrowserController::LaunchRandomGame()
{
    if (!_romBrowserViewModel.IsValid())
        return;
    auto& fileInfoManager = _romBrowserViewModel->GetFileInfoManager();
    u32 gameCount = fileInfoManager.GetGameCount();
    if (gameCount == 0)
        return;
    u32 pick = gRandomGenerator->NextU32(gameCount);
    for (u32 i = 0; i < fileInfoManager.GetItemCount(); i++)
    {
        const auto& item = fileInfoManager.GetItem(i);
        if (item.GetFileType()->GetClassification() != FileTypeClassification::Game)
            continue;
        if (pick == 0)
        {
            // an off-screen random pick usually has no file info loaded yet, so
            // the code is simply not recorded; it is metadata, and the entry is
            // keyed by file name either way
            LaunchFile(item, FindGameCode(i));
            return;
        }
        pick--;
    }
}

FRESULT RomBrowserController::BuildCurrentFolderFilePath(const char* fileName,
    TCHAR* buffer, u32 bufferLength) const
{
    buffer[0] = 0;
    FRESULT folderResult = f_getcwd(buffer, bufferLength);
    int idx = strlcat(buffer, "/", bufferLength);
    // collapse a "//" at the root; guard idx>=2 in case f_getcwd left the
    // buffer empty (then idx==1 and buffer[idx-2] would read out of bounds)
    if (idx >= 2 && buffer[idx - 2] == '/')
    {
        buffer[idx - 1] = 0;
    }
    strlcat(buffer, fileName, bufferLength);
    return folderResult;
}

u16 RomBrowserController::FindSaveSlotsOnCard(const char* romFileName) const
{
    bool savesFolder = GetSaveLocation() == SaveLocation::SavesFolder;
    FILINFO fileInfo;
    // Only a plain "not there" counts as missing: after a read error the save may well be
    // there, and the save picker would then offer it as a new one.
    auto isOnCard = [&fileInfo] (const TCHAR* path)
    {
        FRESULT result = f_stat(path, &fileInfo);
        return result != FR_NO_FILE && result != FR_NO_PATH;
    };
    // "saves/<name>.savN", with the name alone at +6 for the save next to the game
    TCHAR slotPath[6 + 256];
    strcpy(slotPath, "saves/");
    u16 saveSlots = 0;
    for (u32 slot = 1; slot <= IGameDataService::kMaxSaveSlot; slot++)
    {
        if (BuildSaveFileName(romFileName, slot, &slotPath[6], sizeof(slotPath) - 6) &&
            ((savesFolder && isOnCard(slotPath)) || isOnCard(&slotPath[6])))
        {
            saveSlots |= 1 << slot;
        }
    }
    return saveSlots;
}

void RomBrowserController::ToggleFavorite(const FileInfo& fileInfo, const char* gameCode)
{
    // the path makes the entry navigable from the favorites panel even for
    // games that were marked but never launched
    TCHAR fullPath[256];
    BuildCurrentFolderFilePath(fileInfo.GetFileName(), fullPath,
        sizeof(fullPath) / sizeof(fullPath[0]));
    _gameDataService->ToggleFavorite(fileInfo.GetFileName(), gameCode, fullPath);
    _gameDataService->SaveAsync(_ioTaskQueue);
    if (_favoritesFilter)
    {
        // an unfavorited game must drop out of the filtered view
        _stateMachine.Fire(RomBrowserStateTrigger::ChangeDisplayMode);
    }
}

void RomBrowserController::ToggleCompleted(const FileInfo& fileInfo, const char* gameCode)
{
    TCHAR fullPath[256];
    BuildCurrentFolderFilePath(fileInfo.GetFileName(), fullPath,
        sizeof(fullPath) / sizeof(fullPath[0]));
    _gameDataService->ToggleCompleted(fileInfo.GetFileName(), gameCode, fullPath);
    _gameDataService->SaveAsync(_ioTaskQueue);
    if (_completedFilter)
    {
        // a game unmarked as completed must drop out of the filtered view
        _stateMachine.Fire(RomBrowserStateTrigger::ChangeDisplayMode);
    }
}

void RomBrowserController::ToggleFavoritesFilter()
{
    _favoritesFilter = !_favoritesFilter;
    _stateMachine.Fire(RomBrowserStateTrigger::ChangeDisplayMode);
}

void RomBrowserController::ToggleCompletedFilter()
{
    _completedFilter = !_completedFilter;
    _stateMachine.Fire(RomBrowserStateTrigger::ChangeDisplayMode);
}

void RomBrowserController::ShowGameInfo(const FileInfo& fileInfo)
{
    _triggerFileInfo = FileInfo(fileInfo);
    _stateMachine.Fire(RomBrowserStateTrigger::ShowGameInfo);
}

void RomBrowserController::ShowCheatsOfSelected()
{
    const FileInfo* game = GetSelectedGame();
    if (game && game->GetFileType() == &NdsFileType::sInstance)
        ShowGameInfo(*game);
}

const char* RomBrowserController::CycleLayout()
{
    struct LayoutStep
    {
        RomBrowserLayout layout;
        const char* name;
    };
    // the lists first, from the roomiest to the densest, then the grids
    static constexpr LayoutStep kOrder[] =
    {
        { RomBrowserLayout::BannerList, "Banner list" },
        { RomBrowserLayout::SmallIconList, "Small icon list" },
        { RomBrowserLayout::FileList, "Compact list" },
        { RomBrowserLayout::VerticalIconGrid, "Icon grid" },
        { RomBrowserLayout::HorizontalIconGrid, "Icon row" },
        { RomBrowserLayout::CoverFlow, "Cover flow" }
    };
    constexpr int count = sizeof(kOrder) / sizeof(kOrder[0]);
    auto settings = GetRomBrowserDisplaySettings();
    int next = 0;
    for (int i = 0; i < count; i++)
    {
        if (kOrder[i].layout == settings.layout)
        {
            next = (i + 1) % count;
            break;
        }
    }
    settings.layout = kOrder[next].layout;
    SetRomBrowserDisplaySettings(settings);
    // no sheet will close to save it, so save it now
    _saveSettingsPending = false;
    _ioTaskQueue->Enqueue([this] (const vu8& cancelRequested)
    {
        _appSettingsService->Save();
        return TaskResult<void>::Completed();
    });
    return kOrder[next].name;
}

void RomBrowserController::HideGameInfo()
{
    _stateMachine.Fire(RomBrowserStateTrigger::HideGameInfo);
}

void RomBrowserController::ShowDisplaySettings()
{
    _stateMachine.Fire(RomBrowserStateTrigger::ShowDisplaySettings);
}

void RomBrowserController::ShowRecents()
{
    _stateMachine.Fire(RomBrowserStateTrigger::ShowRecents);
}

void RomBrowserController::ShowFavorites()
{
    _stateMachine.Fire(RomBrowserStateTrigger::ShowFavorites);
}

void RomBrowserController::HideFavorites()
{
    _stateMachine.Fire(RomBrowserStateTrigger::HideFavorites);
}

void RomBrowserController::HideRecents()
{
    _stateMachine.Fire(RomBrowserStateTrigger::HideRecents);
}

void RomBrowserController::ShowStatistics()
{
    _stateMachine.Fire(RomBrowserStateTrigger::ShowStatistics);
}

// only games: deleting folders would need recursion, and deleting random
// support files from the launcher is asking for trouble. The app bar asks the
// same question to decide whether to dim its delete button, so the button and
// the action can never disagree about what is deletable.
bool RomBrowserController::CanDeleteSelected() const
{
    return GetSelectedGame() != nullptr;
}

void RomBrowserController::RequestDeleteSelected()
{
    if (!CanDeleteSelected())
        return;
    int selectedItem = _romBrowserViewModel->GetSelectedItem();
    const auto& item = _romBrowserViewModel->GetFileInfoManager().GetItem(selectedItem);

    StringUtil::Copy(_deleteRomFileName, item.GetFileName(),
        sizeof(_deleteRomFileName) / sizeof(_deleteRomFileName[0]));
    // "<name minus extension>.sav" is the save convention used by the loader
    // and by the gba emulators next to their roms
    StringUtil::Copy(_deleteSaveFileName, _deleteRomFileName,
        sizeof(_deleteSaveFileName) / sizeof(_deleteSaveFileName[0]));
    TCHAR* dot = strrchr(_deleteSaveFileName, '.');
    if (dot)
        *dot = 0;
    strlcat(_deleteSaveFileName, ".sav", sizeof(_deleteSaveFileName));
    // An emulator run through a file association may not follow that convention, and a
    // "<name>.sav" next to its rom may then be the save of a DS game with the same name,
    // so deleting such a rom keeps that save. The dialog says it stays.
    _deleteKeepsSave = !item.GetFileType()->HasKnownSave();
    // With the saves folder on, the loader looks in "saves/" first, so that is the save
    // that goes with the game when it is there. Only when the folder has none does the
    // save next to the game go, as before: with a folder save present, the one next to
    // it may belong to a game of another system with the same name.
    _deleteFolderSaveFileName[0] = 0;
    if (_appSettingsService->GetAppSettings().saveLocation == SaveLocation::SavesFolder &&
        item.GetFileType()->UsesLoaderSave() &&
        strlen(_deleteSaveFileName) + 6 < sizeof(_deleteFolderSaveFileName))
    {
        strcpy(_deleteFolderSaveFileName, "saves/");
        strcat(_deleteFolderSaveFileName, _deleteSaveFileName);
    }
    // Existence checks drive only the confirm dialog's wording; ConfirmDelete
    // deletes the save without checking it is there, so a wrong answer here
    // never leaves the save behind. At worst the dialog names the save next
    // to the game while the one in the folder is what goes.
    FILINFO fileInfo;
    _deleteSaveInFolder = _deleteFolderSaveFileName[0] != 0 &&
        f_stat(_deleteFolderSaveFileName, &fileInfo) == FR_OK;
    _deleteHasSave = _deleteSaveInFolder || f_stat(_deleteSaveFileName, &fileInfo) == FR_OK;
    // The slot saves hold the game's progress just like the regular one, and nothing else
    // would ever clean them up. Only a game the loader keeps the save of has slots: for an
    // emulator's rom, a "<name>.sav1" next to it would belong to a DS game.
    _deleteSaveSlots = !_deleteKeepsSave && item.GetFileType()->UsesLoaderSave();
    _deleteExtraSaveCount = 0;
    if (_deleteSaveSlots && !item.AreSaveSlotsIncomplete())
    {
        // noted when the folder was read, in either place, so counting them reads nothing
        _deleteExtraSaveCount = __builtin_popcount(item.GetSaveSlots() & ~1u);
    }
    else if (_deleteSaveSlots)
    {
        // The saves folder wasn't read to its end, so look for each one: the dialog
        // must not name fewer saves than ConfirmDelete deletes.
        _deleteExtraSaveCount = __builtin_popcount(FindSaveSlotsOnCard(_deleteRomFileName));
    }

    _stateMachine.Fire(RomBrowserStateTrigger::ShowDeleteConfirm);
}

void RomBrowserController::FormatNowDateTime(TCHAR* buffer, u32 bufferLength) const
{
    rtc_datetime_t dateTime;
    rtc_readDateTime(&dateTime);
    // the rtc registers hold BCD values, which %x renders as decimal digits
    mini_snprintf(buffer, bufferLength, "20%02x-%02x-%02x %02x:%02x",
        dateTime.date.year, dateTime.date.month, dateTime.date.monthDay,
        dateTime.time.hour, dateTime.time.minute);
}

void RomBrowserController::CancelDelete()
{
    _stateMachine.Fire(RomBrowserStateTrigger::HideDeleteConfirm);
}

void RomBrowserController::ConfirmDelete()
{
    _ioTaskQueue->Enqueue([this] (const vu8& cancelRequested)
    {
        FRESULT result = f_unlink(_deleteRomFileName);
        if (result != FR_OK)
        {
            LOG_ERROR("Couldn't delete file (%d)\n", result);
        }
        else if (!_deleteKeepsSave)
        {
            DeleteSave(_deleteFolderSaveFileName, _deleteSaveFileName);
            if (_deleteSaveSlots)
            {
                // Heap-allocated so it doesn't live on the io task's stack.
                // "saves/<name>.savN", with the name alone at +6 for the save next to the game
                const u32 slotPathLength = 6 + 256;
                auto slotPath = std::make_unique<TCHAR[]>(slotPathLength);
                strcpy(slotPath.get(), "saves/");
                for (u32 slot = 1; slot <= IGameDataService::kMaxSaveSlot; slot++)
                {
                    if (BuildSaveFileName(_deleteRomFileName, slot, &slotPath[6], slotPathLength - 6))
                    {
                        DeleteSave(_deleteFolderSaveFileName[0] != 0 ? slotPath.get() : "", &slotPath[6]);
                    }
                }
            }
        }
        _deleteCompleted = true;
        return TaskResult<void>::Completed();
    });
}

// Deletes the save without checking it is there: its name is derived from the rom and
// f_unlink harmlessly returns FR_NO_FILE when there is none. Do NOT gate on a main-thread
// existence check — SD access from that thread is unreliable and used to skip this. The
// saves folder goes first; only when it has nothing does the save next to the rom go, as
// before. Any other failure leaves both alone: the dialog named the folder save, so no
// other file may go.
void RomBrowserController::DeleteSave(const char* folderSaveFileName, const char* saveFileName)
{
    FRESULT saveResult = folderSaveFileName[0] == 0
        ? FR_NO_PATH
        : f_unlink(folderSaveFileName);
    if (saveResult == FR_NO_FILE || saveResult == FR_NO_PATH)
    {
        f_unlink(saveFileName);
    }
    else if (saveResult != FR_OK)
    {
        LOG_ERROR("Couldn't delete %s (%d)\n", folderSaveFileName, saveResult);
    }
}

void RomBrowserController::HideStatistics()
{
    _stateMachine.Fire(RomBrowserStateTrigger::HideStatistics);
}

void RomBrowserController::ShowMenu()
{
    // the favorites page is a list of paths: what the menu does is done in the game's folder
    if (_page == BrowserPage::Favorites || _page == BrowserPage::GbaNor)
    {
        PostToast(_page == BrowserPage::Favorites ? "Open the game's folder first" : "Manage NOR games on the cart");
        return;
    }
    _stateMachine.Fire(RomBrowserStateTrigger::ShowMenu);
}

void RomBrowserController::HideMenu()
{
    _stateMachine.Fire(RomBrowserStateTrigger::HideMenu);
}

void RomBrowserController::ShowAbout()
{
    _stateMachine.Fire(RomBrowserStateTrigger::ShowAbout);
}

void RomBrowserController::HideAbout()
{
    _stateMachine.Fire(RomBrowserStateTrigger::HideAbout);
}

void RomBrowserController::HideDisplaySettings()
{
    if (_saveSettingsPending)
    {
        _saveSettingsPending = false;
        _ioTaskQueue->Enqueue([this] (const vu8& cancelRequested)
        {
            _appSettingsService->Save();
            return TaskResult<void>::Completed();
        });
    }
    _stateMachine.Fire(RomBrowserStateTrigger::HideDisplaySettings);
}

void RomBrowserController::ShowGlobalSettings()
{
    // a header read, quick: the sheet names the cart that is in the slot now
    _gbaCart = gbaBoot_detect();
    _stateMachine.Fire(RomBrowserStateTrigger::ShowGlobalSettings);
}

void RomBrowserController::HideGlobalSettings()
{
    _stateMachine.Fire(RomBrowserStateTrigger::HideGlobalSettings);
}

bool RomBrowserController::IsAutoStartEnabled() const
{
    return _appSettingsService->GetAppSettings().autoStart;
}

void RomBrowserController::SetAutoStartEnabled(bool enabled)
{
    _appSettingsService->GetAppSettings().autoStart = enabled;
    _ioTaskQueue->Enqueue([this] (const vu8& cancelRequested)
    {
        _appSettingsService->Save();
        return TaskResult<void>::Completed();
    });
}

bool RomBrowserController::IsKeySoundsEnabled() const
{
    return _appSettingsService->GetAppSettings().keySounds;
}

void RomBrowserController::SetKeySoundsEnabled(bool enabled)
{
    _appSettingsService->GetAppSettings().keySounds = enabled;
    KeySounds::SetEnabled(enabled);
    _ioTaskQueue->Enqueue([this] (const vu8& cancelRequested)
    {
        _appSettingsService->Save();
        return TaskResult<void>::Completed();
    });
}

void RomBrowserController::SaveAppSettingsAsync()
{
    _ioTaskQueue->Enqueue([this] (const vu8& cancelRequested)
    {
        _appSettingsService->Save();
        return TaskResult<void>::Completed();
    });
}

bool RomBrowserController::IsGbaSupported() const
{
    return gbaBoot_isSupported();
}

bool RomBrowserController::IsGbaBottomScreen() const
{
    // one setting for both: what the GBA slot job reads (the bottom screen when never set)
    s8 screen = _appSettingsService->GetAppSettings().gbaScreen;
    return screen >= 0 ? screen == 1 : true;
}

void RomBrowserController::SetGbaBottomScreen(bool bottom)
{
    _appSettingsService->GetAppSettings().gbaScreen = bottom ? 1 : 0;
    SaveAppSettingsAsync();
}

int RomBrowserController::GetScreenSaverMinutes() const
{
    return _appSettingsService->GetAppSettings().screenSaverMinutes;
}

void RomBrowserController::SetScreenSaverMinutes(int minutes)
{
    _appSettingsService->GetAppSettings().screenSaverMinutes = minutes;
    SaveAppSettingsAsync();
}

bool RomBrowserController::IsBootIntroEnabled() const
{
    return _appSettingsService->GetAppSettings().bootIntro;
}

void RomBrowserController::SetBootIntroEnabled(bool enabled)
{
    _appSettingsService->GetAppSettings().bootIntro = enabled;
    SaveAppSettingsAsync();
}

void RomBrowserController::SetInfoPanelEnabled(bool enabled)
{
    _appSettingsService->GetAppSettings().infoPanel = enabled;
    SaveAppSettingsAsync();
    _stateMachine.Fire(RomBrowserStateTrigger::ChangeDisplayMode);
}

int RomBrowserController::GetClassicTheme() const
{
    return _appSettingsService->GetAppSettings().classicTheme;
}

void RomBrowserController::SetClassicTheme(int index)
{
    _appSettingsService->GetAppSettings().classicTheme = index;
    classic::SetCurrent(index);
    SaveAppSettingsAsync();
}

bool RomBrowserController::IsShowUnknownFilesEnabled() const
{
    return _appSettingsService->GetAppSettings().showUnknownFiles;
}

void RomBrowserController::SetShowUnknownFilesEnabled(bool enabled)
{
    _appSettingsService->GetAppSettings().showUnknownFiles = enabled;
    _ioTaskQueue->Enqueue([this] (const vu8& cancelRequested)
    {
        _appSettingsService->Save();
        return TaskResult<void>::Completed();
    });
    _stateMachine.Fire(RomBrowserStateTrigger::ChangeDisplayMode);
}

bool RomBrowserController::IsShowHiddenGamesEnabled() const
{
    return _appSettingsService->GetAppSettings().showHiddenGames;
}

void RomBrowserController::SetShowHiddenGamesEnabled(bool enabled)
{
    _appSettingsService->GetAppSettings().showHiddenGames = enabled;
    _ioTaskQueue->Enqueue([this] (const vu8& cancelRequested)
    {
        _appSettingsService->Save();
        return TaskResult<void>::Completed();
    });
    _stateMachine.Fire(RomBrowserStateTrigger::ChangeDisplayMode);
}

bool RomBrowserController::IsSelectedHidden() const
{
    const FileInfo* game = GetSelectedGame();
    if (!game)
        return false;
    const auto* entry = _gameDataService->GetEntry(game->GetFileName());
    return entry && entry->hidden;
}

void RomBrowserController::ToggleHiddenOfSelected()
{
    const FileInfo* game = GetSelectedGame();
    if (!game)
        return;
    bool hiding = !IsSelectedHidden();
    if (hiding && !IsShowHiddenGamesEnabled())
    {
        // the game leaves the list, so the highlight moves to the one after it, or
        // before it at the end
        auto& files = _romBrowserViewModel->GetFileInfoManager();
        int selected = _romBrowserViewModel->GetSelectedItem();
        int count = (int)files.GetItemCount();
        int neighbor = selected + 1 < count ? selected + 1 : selected - 1;
        _selectAfterRebuild[0] = 0;
        if (neighbor >= 0)
            strlcpy(_selectAfterRebuild, files.GetItem(neighbor).GetFileName(), sizeof(_selectAfterRebuild));
    }
    _gameDataService->ToggleHidden(game->GetFileName(), nullptr);
    _gameDataService->SaveAsync(_ioTaskQueue);
    _stateMachine.Fire(RomBrowserStateTrigger::ChangeDisplayMode);
}

int RomBrowserController::GetRefreshLevel() const
{
    return _appSettingsService->GetAppSettings().refreshLevel;
}

void RomBrowserController::SetRefreshLevel(int level)
{
    _appSettingsService->GetAppSettings().refreshLevel = level;
    FrameRate::SetLevel(level);
    _ioTaskQueue->Enqueue([this] (const vu8& cancelRequested)
    {
        _appSettingsService->Save();
        return TaskResult<void>::Completed();
    });
}

void RomBrowserController::GotoSettingsScreen()
{
    _stateMachine.Fire(RomBrowserStateTrigger::GotoSettingsScreen);
}

void RomBrowserController::GotoGbaSlot()
{
    _stateMachine.Fire(RomBrowserStateTrigger::GotoGbaSlot);
}

void RomBrowserController::GotoGbaTool(int tool)
{
    if (tool == 0)
    {
        _appSettingsService->GetAppSettings().gbaGame = ""; // the Supercard's own menu
        SaveAppSettingsAsync();
    }
    if (_fileJob)
        return;
    if (tool == 0)
    {
        BeginGbaLaunch();
        return;
    }
    static const GbaTools::Tool kTools[] = { GbaTools::Tool::Check, GbaTools::Tool::Backup, GbaTools::Tool::Update,
        GbaTools::Tool::Rescue, GbaTools::Tool::Usb };
    const GbaTools::Tool wanted = kTools[std::clamp(tool - 1, 0, 4)];
    _fileJob = std::make_unique<FileJob>();
    _fileJob->Start([wanted] (FileJob& job) { GbaTools::Run(job, wanted); });
}

// The switch to GBA mode: the job asks what needs asking (the cart, the firmware, the save backup) in the
// windows of this screen, then the process that does the switch takes over.
void RomBrowserController::BeginGbaLaunch()
{
    if (_fileJob)
        return;
    const auto& settings = _appSettingsService->GetAppSettings();
    std::string game = settings.gbaGame.GetString();
    const bool saveBackup = settings.gbaSaveBackup;
    _fileJob = std::make_unique<FileJob>();
    _fileJob->Start([game, saveBackup] (FileJob& job) { GbaTools::Prepare(job, game.c_str(), saveBackup); });
}

int RomBrowserController::GetGbaBacklight() const
{
    const auto& settings = _appSettingsService->GetAppSettings();
    int level = settings.gbaBacklight >= 0 ? settings.gbaBacklight :
        settings.backlightLevel >= 0 ? settings.backlightLevel : PersonalData->defaultBrightness;
    return level & 3;
}

void RomBrowserController::SetGbaBacklight(int level)
{
    _appSettingsService->GetAppSettings().gbaBacklight = (s8)(level & 3);
    SaveAppSettingsAsync();
}

bool RomBrowserController::GetGbaFlag(int which) const
{
    const auto& settings = _appSettingsService->GetAppSettings();
    return which == 0 ? settings.gbaBorder : which == 1 ? settings.gbaBorderInfo : settings.gbaSaveBackup;
}

void RomBrowserController::SetGbaFlag(int which, bool on)
{
    auto& settings = _appSettingsService->GetAppSettings();
    if (which == 0)
        settings.gbaBorder = on;
    else if (which == 1)
        settings.gbaBorderInfo = on;
    else
        settings.gbaSaveBackup = on;
    SaveAppSettingsAsync();
}

const FileInfo* RomBrowserController::GetSelectedItem() const
{
    if (!_romBrowserViewModel.IsValid())
        return nullptr;
    int selectedItem = _romBrowserViewModel->GetSelectedItem();
    if (selectedItem < 0)
        return nullptr;
    return &_romBrowserViewModel->GetFileInfoManager().GetItem(selectedItem);
}

bool RomBrowserController::CanUseFileMenu() const
{
    return _page == BrowserPage::NdsSd || _page == BrowserPage::GbaSd;
}

void RomBrowserController::ShowFileMenu()
{
    if (!CanUseFileMenu())
    {
        PostToast(_page == BrowserPage::Favorites ? "Open the game's folder first" : "Unavailable on this page");
        return;
    }
    _stateMachine.Fire(RomBrowserStateTrigger::ShowFileMenu);
}

void RomBrowserController::HideFileMenu()
{
    _stateMachine.Fire(RomBrowserStateTrigger::HideFileMenu);
}

void RomBrowserController::SetMultiSelect(bool multiSelect)
{
    _multiSelect = multiSelect;
    if (!multiSelect)
        _marked.clear();
    PostToast(multiSelect ? "A: mark   SELECT: menu" : "Marks cleared");
}

void RomBrowserController::ToggleMark(const char* name)
{
    for (size_t i = 0; i < _marked.size(); i++)
    {
        if (_marked[i] == name)
        {
            _marked.erase(_marked.begin() + i);
            char text[48];
            mini_snprintf(text, sizeof(text), "Unmarked: %d", (int)_marked.size());
            PostToast(text);
            return;
        }
    }
    _marked.push_back(name);
    char text[48];
    mini_snprintf(text, sizeof(text), "Marked: %d", (int)_marked.size());
    PostToast(text);
}

void RomBrowserController::MarkAll()
{
    if (!_romBrowserViewModel.IsValid())
        return;
    _marked.clear();
    auto& manager = _romBrowserViewModel->GetFileInfoManager();
    for (u32 i = 0; i < manager.GetItemCount(); i++)
        _marked.push_back(manager.GetItem(i).GetFileName());
    char text[48];
    mini_snprintf(text, sizeof(text), "Marked: %d", (int)_marked.size());
    PostToast(text);
}

void RomBrowserController::ClearMarks()
{
    _marked.clear();
    PostToast("Marks cleared");
}

std::vector<std::string> RomBrowserController::GetTargetPaths() const
{
    std::vector<std::string> paths;
    char path[300];
    if (!_marked.empty())
    {
        for (const auto& name : _marked)
        {
            path_join(path, sizeof(path), _cwdPath, name.c_str());
            paths.push_back(path);
        }
    }
    else if (const FileInfo* item = GetSelectedItem())
    {
        path_join(path, sizeof(path), _cwdPath, item->GetFileName());
        paths.push_back(path);
    }
    return paths;
}

u32 RomBrowserController::GetTargetCount() const
{
    if (!_marked.empty())
        return (u32)_marked.size();
    return GetSelectedItem() ? 1 : 0;
}

bool RomBrowserController::IsTargetAGame() const
{
    return _marked.empty() && GetSelectedGame() != nullptr;
}

void RomBrowserController::CopyToClipboard(bool cut)
{
    auto paths = GetTargetPaths();
    if (paths.empty())
    {
        PostToast("Nothing selected");
        return;
    }
    gFileClipboard.items = paths;
    gFileClipboard.cut = cut;
    char text[48];
    mini_snprintf(text, sizeof(text), cut ? "Cut: %d" : "Copied: %d", (int)paths.size());
    PostToast(text);
    _marked.clear();
}

void RomBrowserController::RunFileAction(FileAction action)
{
    FileActionRequest request;
    request.action = action;
    switch (action)
    {
        case FileAction::Paste:
            if (gFileClipboard.items.empty())
            {
                PostToast("The clipboard is empty");
                return;
            }
            request.items = gFileClipboard.items;
            request.cut = gFileClipboard.cut;
            request.targetDir = _cwdPath;
            break;
        case FileAction::NewFolder:
            request.targetDir = _cwdPath;
            break;
        default:
            request.items = GetTargetPaths();
            if (request.items.empty())
            {
                PostToast("Nothing selected");
                return;
            }
            // a rename and an info are about one item
            if ((action == FileAction::Rename || action == FileAction::Info) && request.items.size() > 1)
                request.items.resize(1);
            break;
    }
    if (_fileJob)
        return;
    _marked.clear();
    _multiSelect = false;
    // the menu goes down and the job's windows come up in its place
    if (_stateMachine.GetCurrentState() == RomBrowserState::FileMenu)
        _stateMachine.Fire(RomBrowserStateTrigger::HideFileMenu);
    _fileJob = std::make_unique<FileJob>();
    _fileJob->Start([request] (FileJob& job) { fileActions_run(job, request); });
}

bool RomBrowserController::IsPageAvailable(BrowserPage page) const
{
    if (page == BrowserPage::GbaSd || page == BrowserPage::GbaNor)
        return IsGbaSupported();
    return true;
}

void RomBrowserController::SetPage(BrowserPage page)
{
    if (page == _page || !IsPageAvailable(page))
        return;
    // only from the list itself: a sheet or a launch in progress keeps its page
    if (_stateMachine.GetCurrentState() != RomBrowserState::Browser)
        return;
    // where the page left is picked up again when it comes back
    if (_page == BrowserPage::NdsSd || _page == BrowserPage::GbaSd)
        StringUtil::Copy(_pagePaths[(int)_page], _cwdPath, sizeof(_pagePaths[0]) / sizeof(TCHAR));
    if (_page == BrowserPage::GbaSd)
        _gbaUnmountPending = true;
    _page = page;
    const TCHAR* target = _pagePaths[(int)page];
    static const char* const kNames[] = { "Favorites", "NDS SD", "GBA SD", "GBA NOR" };
    (void)kNames; // the classic screen's tabs show the page
    if (target[0] == 0)
    {
        switch (page)
        {
            case BrowserPage::Favorites: target = "fav:"; break;
            case BrowserPage::GbaSd: target = "gba:/"; break;
            case BrowserPage::GbaNor: target = "nor:"; break;
            default: target = "fat:/"; break;
        }
    }
    NavigateToPath(target);
}

void RomBrowserController::NextPage()
{
    int page = (int)_page;
    for (int i = 0; i < (int)BrowserPage::Count; i++)
    {
        page = (page + 1) % (int)BrowserPage::Count;
        if (IsPageAvailable((BrowserPage)page))
        {
            SetPage((BrowserPage)page);
            return;
        }
    }
}

void RomBrowserController::PreviousPage()
{
    int page = (int)_page;
    for (int i = 0; i < (int)BrowserPage::Count; i++)
    {
        page = (page + (int)BrowserPage::Count - 1) % (int)BrowserPage::Count;
        if (IsPageAvailable((BrowserPage)page))
        {
            SetPage((BrowserPage)page);
            return;
        }
    }
}

__attribute__((noinline)) std::unique_ptr<SdFolder> RomBrowserController::CreateFavoritesFolder()
{
    int bufferSize = 8;
    int count = 0;
    auto fileInfos = (FileInfo**)malloc(sizeof(FileInfo*) * bufferSize);
    auto info = std::make_unique<FILINFO>();
    // on the heap: this runs on the io thread, whose stack is small
    auto folderBuffer = std::make_unique<TCHAR[]>(256);
    TCHAR* folder = folderBuffer.get();
    u32 entryCount = _gameDataService->GetEntryCount();
    for (u32 i = 0; i < entryCount && fileInfos; i++)
    {
        const auto& entry = _gameDataService->GetEntryByIndex(i);
        const char* path = entry.path.GetString();
        // games of the Supercard's card belong to the GBA page
        if (!entry.favorite || path[0] == 0 || !strncmp(path, "gba:", 4))
            continue;
        StringUtil::Copy(folder, path, 256); // not sizeof: folder is a pointer to the heap buffer
        TCHAR* slash = strrchr(folder, '/');
        if (!slash)
            continue;
        // "fat:/game.nds" has its folder at the root
        if (slash == folder || slash[-1] == ':')
            slash[1] = 0;
        else
            *slash = 0;
        Directory directory;
        if (directory.Open(folder) != FR_OK)
            continue;
        bool found = f_stat(path, info.get()) == FR_OK && !(info->fattrib & AM_DIR);
        directory.Close();
        if (!found)
            continue;
        // the name is the path from the root: with the root as the current folder, everything
        // that adds the name to the folder finds the game
        const char* name = strchr(path, ':');
        name = name ? name + 1 : path;
        while (*name == '/')
            name++;
        if (count >= bufferSize)
        {
            bufferSize *= 2;
            auto grown = (FileInfo**)realloc(fileInfos, sizeof(FileInfo*) * bufferSize);
            if (!grown)
                break;
            fileInfos = grown;
        }
        Directory root;
        if (root.Open("fat:/") != FR_OK)
            continue;
        fileInfos[count++] = new FileInfo(name, _fileTypeProvider.GetFileType(name),
            FastFileRef(root.GetFatFsDirectory()->obj.fs, info.get()), info->fattrib);
        root.Close();
    }
    if (!fileInfos)
        return nullptr;
    return std::make_unique<SdFolder>(fileInfos, count);
}

__attribute__((noinline)) std::unique_ptr<SdFolder> RomBrowserController::CreateNorFolder()
{
    // on the heap: this runs on the io thread, whose stack is small
    auto games = std::make_unique<std::vector<GbaNorGame>>();
    int error = GbaNor::Load(*games);
    if (error != 0)
        PostToast(error == -1 ? "No Supercard found" : error == -2 ? "No NOR games on the cart" : "NOR table cannot be read");
    auto fileInfos = (FileInfo**)malloc(sizeof(FileInfo*) * (games->size() + 1));
    int count = 0;
    if (fileInfos)
    {
        // nothing on the card stands behind these entries
        auto none = std::make_unique<FILINFO>();
        memset(none.get(), 0, sizeof(FILINFO));
        for (const auto& game : *games)
        {
            fileInfos[count++] = new FileInfo(game.name, &NorFileType::sInstance,
                FastFileRef((FATFS*)nullptr, none.get()), 0);
        }
    }
    return std::make_unique<SdFolder>(fileInfos, count);
}

__attribute__((noinline)) bool RomBrowserController::PrepareVirtualPage(const TCHAR* path)
{
    bool favorites = !strncmp(path, "fav:", 4);
    bool nor = !strncmp(path, "nor:", 4);
    bool gba = !strncmp(path, "gba:", 4);
    if (_gbaUnmountPending)
    {
        _gbaUnmountPending = false;
        if (!gba)
            GbaVolume::Unmount();
    }
    if (gba)
    {
        int error = 0;
        if (GbaVolume::Mount(error))
            return false; // a real folder, read the usual way
        PostToast(error < 0 ? "No Supercard found" : "GBA SD card unavailable");
        // nothing to list: an empty page, with the DS card as the current folder
        f_chdir("fat:/");
        auto files = (FileInfo**)malloc(sizeof(FileInfo*));
        _newSdFolder = std::make_unique<SdFolder>(files, 0);
        StringUtil::Copy(_cwdPath, "gba:/", sizeof(_cwdPath) / sizeof(TCHAR));
        return true;
    }
    if (!favorites && !nor)
        return false;
    f_chdir("fat:/");
    if (favorites)
    {
        _newSdFolder = CreateFavoritesFolder();
    }
    else
    {
        _newSdFolder = CreateNorFolder();
    }
    StringUtil::Copy(_cwdPath, favorites ? "fav:" : "nor:", sizeof(_cwdPath) / sizeof(TCHAR));
    return true;
}

void RomBrowserController::SetRomBrowserDisplaySettings(
    const RomBrowserDisplaySettings& romBrowserDisplaySettings)
{
    _appSettingsService->GetAppSettings().romBrowserDisplaySettings = romBrowserDisplaySettings;
    Render2D::sEnabled = romBrowserDisplaySettings.list2D;
    _saveSettingsPending = true;
    _stateMachine.Fire(RomBrowserStateTrigger::ChangeDisplayMode);
}

void RomBrowserController::SetBacklightLevel(int level)
{
    if (level < 0 || level > 3)
        return;
    auto& appSettings = _appSettingsService->GetAppSettings();
    if (appSettings.backlightLevel != level)
    {
        appSettings.backlightLevel = (s8)level;
        _saveSettingsPending = true;
    }
    // apply immediately; no browser rebuild is needed for this
    backlight_setLevel(level);
}

bool RomBrowserController::HasBacklightLevels() const
{
    return backlight_hasLevels();
}

void RomBrowserController::SavePendingGameData()
{
    _gameDataService->SavePendingAsync(_ioTaskQueue);
}

void RomBrowserController::Update()
{
    SavePendingGameData();
    if (_fileJob && _fileJob->Update())
    {
        const bool refresh = _fileJob->TakeRefresh();
        const bool launch = _fileJob->TakeLaunch();
        _fileJob.reset();
        if (launch)
            GotoGbaSlot(); // the cart is ready for the switch: the process that does it takes over
        else if (refresh)
        {
            // what the job did shows in the folder: read again by its full name (the card's page needs the drive)
            TCHAR here[300];
            StringUtil::Copy(here, _cwdPath, sizeof(here) / sizeof(TCHAR));
            NavigateToPath(here);
        }
    }
    if (_deleteCompleted)
    {
        _deleteCompleted = false;
        // the deleted game's favorite/stats entry goes with it
        _gameDataService->RemoveEntry(_deleteRomFileName);
        _gameDataService->SaveAsync(_ioTaskQueue);
        // reload the current folder so the deleted file disappears
        NavigateToPath(".");
    }
    _stateMachine.Update();
    if (_stateMachine.HasStateChanged())
    {
        HandleTrigger();
    }
    switch (_stateMachine.GetCurrentState())
    {
        case RomBrowserState::Start:
        {
            LOG_DEBUG("RomBrowserState::Start\n");
            // a launcher boot closes the session the last launch opened, with the
            // play time Pico Loader Enhanced measured
            if (_gameDataService->CloseOpenSession(pload_getPlaySeconds()))
            {
                _gameDataService->SaveAsync(_ioTaskQueue);
            }
            const auto& lastUsed = _appSettingsService->GetAppSettings().lastUsedFilePath;
            // Auto start goes once a power-on: coming back from the settings screen
            // also passes through here, and B held at the switch-on skips it.
            static bool sAutoStartChecked = false;
            if (!sAutoStartChecked)
            {
                sAutoStartChecked = true;
                _autoStartPending = _appSettingsService->GetAppSettings().autoStart &&
                    strlen(lastUsed.GetString()) != 0 && !BootKeys::IsHeld(1 << 1);
            }
            if (strlen(lastUsed.GetString()) != 0)
            {
                NavigateToPath(lastUsed.GetString());
            }
            else
            {
                NavigateToPath("/");
            }
            break;
        }
        case RomBrowserState::Browser:
        {
            if (_autoStartPending && !_stateMachine.HasStateChanged())
            {
                _autoStartPending = false;
                TryAutoStart();
                break;
            }
            // once, a frame after the first listing shows, so it waits behind that listing's icons
            if (!_loaderApiVersionQueued && !_stateMachine.HasStateChanged())
            {
                _loaderApiVersionQueued = true;
                _ioTaskQueue->Enqueue([this] (const vu8& cancelRequested)
                {
                    _loaderSetsGameLanguage = pload_readApiVersion() >= 4;
                    return TaskResult<void>::Completed();
                });
            }
            break;
        }
        case RomBrowserState::LoadingFolder:
        {
            if (_navigateTask.GetTask().IsCompletedSuccessfully())
            {
                _navigateTask.Dispose();
                _stateMachine.Fire(RomBrowserStateTrigger::FolderLoadDone);
            }
            break;
        }
        case RomBrowserState::Launching:
        {
            if (_launchCheckTask.IsValid() && _launchCheckTask.GetTask().IsCompleted())
            {
                _launchCheckTask.Dispose();
                LaunchRefusal refusal = _launchRefusal;
                if (refusal == LaunchRefusal::None)
                {
                    sLaunchFrameChecked = VBlank::GetFrames();
                    BeginLaunch();
                }
                else
                {
                    if (refusal == LaunchRefusal::ApplicationMissing)
                    {
                        // the toast is narrow: name the file, the docs say where it goes
                        const char* app = _triggerFileInfo.GetFileType()->GetApplicationPath();
                        const char* slash = app ? strrchr(app, '/') : nullptr;
                        mini_snprintf(_launchRefusedText, sizeof(_launchRefusedText),
                            "Missing %s", slash ? slash + 1 : (app ? app : "emulator"));
                    }
                    else if (refusal == LaunchRefusal::DsiOnly)
                    {
                        StringUtil::Copy(_launchRefusedText, "Requires a DSi or 3DS", sizeof(_launchRefusedText));
                    }
                    else if (refusal == LaunchRefusal::SaveNameTooLong)
                    {
                        // the picker calls it Save N, so the toast does too. 117 pixels of
                        // the toast's 128, which "File name too long" went past
                        mini_snprintf(_launchRefusedText, sizeof(_launchRefusedText),
                            "Name too long for Save %d", (int)_launchSaveSlot);
                    }
                    else if (refusal == LaunchRefusal::FolderPathTooLong)
                    {
                        StringUtil::Copy(_launchRefusedText, "Folder path too long", sizeof(_launchRefusedText));
                    }
                    else
                    {
                        StringUtil::Copy(_launchRefusedText, "Unable to read the game", sizeof(_launchRefusedText));
                    }
                    _stateMachine.Fire(RomBrowserStateTrigger::LaunchRefused);
                }
            }
            break;
        }
        default:
        {
            break;
        }
    }
}

void RomBrowserController::HandleTrigger()
{
    switch (_stateMachine.GetLastTrigger())
    {
        case RomBrowserStateTrigger::Navigate:
            HandleNavigateTrigger();
            break;

        case RomBrowserStateTrigger::FolderLoadDone:
            HandleFolderLoadDoneTrigger();
            break;

        case RomBrowserStateTrigger::Launch:
            HandleLaunchTrigger();
            break;

        case RomBrowserStateTrigger::ChangeDisplayMode:
            HandleChangeDisplayModeTrigger();
            break;

        case RomBrowserStateTrigger::GotoSettingsScreen:
            HandleGotoSettingsScreenTrigger();
            break;

        case RomBrowserStateTrigger::GotoGbaSlot:
            gProcessManager.Goto<GbaSlotProcess>();
            break;

        default:
            break;
    }
}

void RomBrowserController::HandleNavigateTrigger()
{
    LOG_DEBUG("RomBrowserStateTrigger::Navigate\n");
    _navigateTask = _ioTaskQueue->Enqueue([this] (const vu8& cancelRequested)
    {
        if (!_coverRepository)
        {
            _coverRepository = std::make_unique<CoverRepository>();
            _coverRepository->Initialize();
        }
        if (!_iconRepository)
        {
            _iconRepository = std::make_unique<IconRepository>();
            _iconRepository->Initialize();
        }
        if (!_bannerRepository)
        {
            _bannerRepository = std::make_unique<BannerRepository>();
            _bannerRepository->Initialize();
        }
        if (!_cheatRepository)
        {
            _cheatRepository = UsrCheatRepositoryFactory().FromUsrCheatDat("/_pico/usrcheat.dat");
            if (!_cheatRepository)
            {
                // When usrcheat.dat is not found or cannot be read use a dummy empty cheat repository
                _cheatRepository = std::make_unique<EmptyCheatRepository>();
            }
        }

        u64 startTick = gTickCounter.GetValue();
        _navigateFileName = nullptr;
        // the favorites, the NOR games and the Supercard's card are pages of their own
        if (PrepareVirtualPage(_navigatePath))
        {
            _bgmService->UpdateBgmForFolder(nullptr);
            return TaskResult<void>::Completed();
        }
        // Going up: land on the folder just left instead of the first entry, so
        // stepping out of a folder does not lose the user's place. The current
        // directory is read here, on the IO thread, because that is the thread
        // that owns the cwd - f_chdir below runs here too, and reading the card
        // from the main thread is unreliable.
        bool gbaPath = !strncmp(_navigatePath, "gba:", 4);
        if (strcmp(_navigatePath, "..") == 0)
        {
            TCHAR currentPath[256];
            if (f_getcwd(currentPath, sizeof(currentPath) / sizeof(currentPath[0])) == FR_OK)
            {
                // "fat:/Games/nds" -> "nds"; at the root the separator is the
                // last character, so there is nothing to preselect
                const TCHAR* folderName = strrchr(currentPath, '/');
                if (folderName && folderName[1] != 0)
                {
                    StringUtil::Copy(_navigateSelectName, folderName + 1,
                        sizeof(_navigateSelectName) / sizeof(_navigateSelectName[0]));
                    _navigateFileName = _navigateSelectName;
                }
            }
        }
        // can't f_stat on a root dir: "/", "fat:/", "gba:/"
        const TCHAR* volumeColon = strchr(_navigatePath, ':');
        bool isRoot = strcmp(_navigatePath, "/") == 0
            || (volumeColon && (volumeColon[1] == 0 || (volumeColon[1] == '/' && volumeColon[2] == 0)));
        if (!isRoot)
        {
            FILINFO fileInfo;
            if (f_stat(_navigatePath, &fileInfo) != FR_OK)
            {
                StringUtil::Copy(_navigatePath, gbaPath ? "gba:/" : "/", sizeof(_navigatePath) / sizeof(_navigatePath[0]));
            }
            else if (!(fileInfo.fattrib & AM_DIR))
            {
                _navigateFileName = strrchr(_navigatePath, '/') + 1;
                _navigateFileName[-1] = 0;
            }
        }
        SdFolderFactory sdFolderFactory { &_fileTypeProvider };
        if (gbaPath)
        {
            // listed by its full name; nothing below may read the DS card for it
            StringUtil::Copy(_cwdPath, _navigatePath, sizeof(_cwdPath) / sizeof(TCHAR));
            if (!strcmp(_cwdPath, "gba:"))
                StringUtil::Copy(_cwdPath, "gba:/", sizeof(_cwdPath) / sizeof(TCHAR));
            _newSdFolder = sdFolderFactory.CreateFromPath(_cwdPath);
            _bgmService->UpdateBgmForFolder(nullptr);
            return TaskResult<void>::Completed();
        }
        f_chdir(_navigatePath);
        f_getcwd(_cwdPath, sizeof(_cwdPath) / sizeof(TCHAR));
        _newSdFolder = sdFolderFactory.CreateFromPath(".");
        if (_newSdFolder)
        {
            // Probed unconditionally, not gated on the current "hide empty
            // folders" setting: the cached bit must already be correct
            // whenever the toggle is flipped later (main thread, no I/O -
            // see HandleChangeDisplayModeTrigger), including while the user
            // is already inside the folder. cwd is still _navigatePath here,
            // so bare relative names resolve without building full paths.
            // readBudget is declared once here and shared across every
            // sibling folder below (HasVisibleContent decrements it, never
            // resets it) - otherwise each sibling would get its own fresh
            // allowance and a folder full of large, mostly-empty siblings
            // (photos, DSi system data, ...) could cost their sum instead of
            // a single bounded worst case for the whole navigation.
            int readBudget = SdFolderFactory::kInitialReadBudget;
            // The saves of each DS game are noted from names this navigation reads anyway:
            // the folder's own entries and, with the saves folder setting on, the saves
            // folder, which the probe below would otherwise read for its emptiness.
            bool savesFolder = _appSettingsService->GetAppSettings().saveLocation == SaveLocation::SavesFolder;
            SaveSlotIndex saveSlotIndex { *_newSdFolder };
            FileInfo* const* files = _newSdFolder->GetFiles();
            for (int i = 0; i < _newSdFolder->GetFileCount(); i++)
            {
                FileInfo* file = files[i];
                if (file->GetFileType()->GetClassification() != FileTypeClassification::Folder)
                {
                    saveSlotIndex.AddSaveFile(file->GetFileName());
                }
                else if (savesFolder && !strcasecmp(file->GetFileName(), "saves"))
                {
                    // The listing hides it in this mode, so its emptiness is never asked,
                    // while the loader uses it even when it is marked hidden.
                    saveSlotIndex.AddSavesFolder(file->GetFileName());
                }
                else
                {
                    // Entries the listing always drops are not worth a single
                    // read: FilterAndSort discards dot-named and hidden ones
                    // unconditionally. On a card that has been in a Mac this is
                    // most of the cost (.Spotlight-V100 alone is a deep tree of
                    // files nobody ever sees) and it changes between sessions,
                    // which made the whole feature look random.
                    if (file->GetFileName()[0] == '.' || file->IsHidden())
                        continue;
                    // Deliberately NOT filter-aware. Emptiness means "has no
                    // content at all", the same answer whatever the favorites or
                    // completed filter is doing, for two reasons: a filter-aware
                    // probe cannot stop at the first game it finds, so a folder
                    // of 200 unmarked roms cost 200 reads and ate the whole
                    // budget (every folder after it then failed open and came
                    // back into view); and the cached answer would go stale the
                    // moment a filter is toggled, since that only rebuilds the
                    // view model - it does not reload the folder. The trade is
                    // that with a filter on, a listed folder may turn out to
                    // hold nothing that matches.
                    file->SetEmptyFolder(!sdFolderFactory.HasVisibleContent(
                        file->GetFileName(), readBudget));
                }
            }
        }
        u64 endTick = gTickCounter.GetValue();
        LOG_DEBUG("Loading files in folder took: %d us\n", (u32)TickCounter::TicksToMicroSeconds(endTick - startTick));

        // folders can bring their own music via a bgm.bcstm inside them
        FILINFO bgmFileInfo;
        if (f_stat("bgm.bcstm", &bgmFileInfo) == FR_OK && !(bgmFileInfo.fattrib & AM_DIR))
        {
            TCHAR bgmPath[256];
            f_getcwd(bgmPath, sizeof(bgmPath) / sizeof(bgmPath[0]));
            int idx = strlcat(bgmPath, "/", sizeof(bgmPath));
            if (bgmPath[idx - 2] == '/')
            {
                bgmPath[idx - 1] = 0;
            }
            strlcat(bgmPath, "bgm.bcstm", sizeof(bgmPath));
            _bgmService->UpdateBgmForFolder(bgmPath);
        }
        else
        {
            _bgmService->UpdateBgmForFolder(nullptr);
        }
        return TaskResult<void>::Completed();
    });
}

void RomBrowserController::HandleFolderLoadDoneTrigger()
{
    LOG_DEBUG("RomBrowserStateTrigger::FolderLoadDone\n");
    _romBrowserViewModel.Reset();
    // marks belong to the folder they were made in
    _marked.clear();
    _sdFolder = std::move(_newSdFolder);
    _romBrowserViewModel = SharedPtr<RomBrowserViewModel>::MakeShared(this, _navigateFileName);
    BackfillFavoritePaths();
}

// Favorites/completed marks made before path recording existed have no
// stored path, so the panels can't navigate to them. The current folder is
// loaded and is the cwd here (main thread, after the navigate IO task), so
// fill in the path of any flagged game found in it — the marks self-heal as
// the user browses, with no card-wide scan.
void RomBrowserController::BackfillFavoritePaths()
{
    // cheap O(entries) gate: once every mark is navigable, skip the
    // O(files x entries) folder scan entirely (steady state on a big library)
    if (!strncmp(_cwdPath, "gba:", 4))
        return;
    if (!_sdFolder || !_gameDataService->HasUnpathedFlaggedEntry())
        return;
    bool changed = false;
    TCHAR fullPath[256];
    const FileInfo* const* files = _sdFolder->GetFiles();
    for (int i = 0; i < _sdFolder->GetFileCount(); i++)
    {
        const FileInfo* file = files[i];
        if (file->GetFileType()->GetClassification() != FileTypeClassification::Game)
            continue;
        BuildCurrentFolderFilePath(file->GetFileName(), fullPath,
            sizeof(fullPath) / sizeof(fullPath[0]));
        if (_gameDataService->BackfillPath(file->GetFileName(), fullPath))
            changed = true;
    }
    if (changed)
        _gameDataService->SaveAsync(_ioTaskQueue);
}

void RomBrowserController::HandleLaunchTrigger()
{
    LOG_DEBUG("RomBrowserStateTrigger::Launch\n");
    if (_triggerFileInfo.GetFileType()->OpensInViewer())
    {
        // text and pictures open in the launcher's own reader and viewer: the path is
        // remembered as for a game, so coming back puts the highlight on the same file
        _ioTaskQueue->Enqueue([this] (const vu8& cancelRequested)
        {
            UpdateLastUsedFilepath();
            ViewerProcess::SetPath(_navigatePath);
            gProcessManager.Goto<ViewerProcess>();
            return TaskResult<void>::Completed();
        });
        return;
    }
    // A launch that can't go as the player asked is turned away before anything about it
    // is recorded: on a DS or DS Lite a DSi-only game can only end in a white screen, a
    // save other than the main one that the loader can't be pointed at would have it open
    // the main save, and without the game's folder no save can be pointed at. All of it
    // needs the card, read on the io thread like every other file access; the browser sits
    // in the Launching state, with input off, until the answer is in.
    const char* applicationPath = _triggerFileInfo.GetFileType()->GetApplicationPath();
    if (!IsDsiOnlyCheckNeeded() && !_triggerFileInfo.GetFileType()->UsesLoaderSave() && !applicationPath)
    {
        BeginLaunch();
        return;
    }
    _launchRefusal = LaunchRefusal::None;
    // the clock is read here, on the main thread, for the copy of the save the check makes
    SaveBackup::FormatNowStamp(_launchStamp);
    _launchCheckTask = _ioTaskQueue->Enqueue([this, applicationPath] (const vu8& cancelRequested)
    {
        FILINFO applicationInfo;
        if (applicationPath && f_stat(applicationPath, &applicationInfo) != FR_OK)
            _launchRefusal = LaunchRefusal::ApplicationMissing;
        else if (IsDsiOnlyCheckNeeded() && NdsRomHeader::IsDsiOnly(_triggerFileInfo.GetFastFileRef()))
            _launchRefusal = LaunchRefusal::DsiOnly;
        else if (_triggerFileInfo.GetFileType()->UsesLoaderSave())
        {
            _launchRefusal = ResolveSavePath();
            if (_launchRefusal == LaunchRefusal::None)
            {
                // a copy of the save as it is before the game runs; one that fails
                // doesn't stop the game, as before there were copies
                auto saveName = std::make_unique<char[]>(FF_LFN_BUF + 8);
                auto savePath = std::make_unique<char[]>(sizeof(_launchSavePath));
                if (BuildSaveFileName(_triggerFileInfo.GetFileName(), _launchSaveSlot,
                    saveName.get(), FF_LFN_BUF + 8))
                {
                    bool hasPath = _launchSavePath[0] != 0
                        ? (StringUtil::Copy(savePath.get(), _launchSavePath, sizeof(_launchSavePath)), true)
                        : BuildCurrentFolderFilePath(saveName.get(), savePath.get(), sizeof(_launchSavePath)) == FR_OK;
                    if (hasPath)
                        SaveBackup::Backup(savePath.get(), saveName.get(), _launchStamp);
                }
            }
        }
        return TaskResult<void>::Completed();
    });
}

bool RomBrowserController::IsDsiOnlyCheckNeeded() const
{
    return !Environment::IsDsiMode() && _triggerFileInfo.GetFileType() == &NdsFileType::sInstance;
}

void RomBrowserController::BeginLaunch()
{
    sLaunchFrameBegin = VBlank::GetFrames();
    bool launchTracking = _appSettingsService->GetAppSettings().launchTracking;
    char lastPlayed[20];
    if (launchTracking)
        FormatNowDateTime(lastPlayed, sizeof(lastPlayed));
    const char* gameCode = _triggerGameCode[0] != 0 ? _triggerGameCode : nullptr;

    // the save picker opens on the save started last time. it is written with launch
    // tracking off too, since the player picked it, but only when it changed
    bool gameDataChanged = false;
    if (_triggerFileInfo.GetFileType()->UsesLoaderSave())
    {
        const auto* entry = _gameDataService->GetEntry(_triggerFileInfo.GetFileName());
        pload_setGameLanguage(entry ? (PicoLoaderGameLanguage)entry->gameLanguage : PLOAD_GAME_LANGUAGE_AUTO);
        u32 lastSaveSlot = entry ? entry->saveSlot : 0;
        // Only a game with more than one save shows the picker, where the dates and names
        // go. One that already has them keeps its main save's date current too, for when
        // it has extra saves again.
        u16 saveSlots = _triggerFileInfo.GetSaveSlots();
        if (_launchSaveSlot != 0 || (saveSlots & ~1u) ||
            _gameDataService->GetSaveInfo(_triggerFileInfo.GetFileName(), 0))
        {
            // the picker and New save offer a free slot as the new save
            bool newSave = _launchSaveSlot != 0 && !(saveSlots & (1 << _launchSaveSlot));
            gameDataChanged = _gameDataService->RecordSaveLaunch(_triggerFileInfo.GetFileName(),
                _launchSaveSlot, newSave, launchTracking ? lastPlayed : nullptr, gameCode);
        }
        if (lastSaveSlot != _launchSaveSlot)
        {
            gameDataChanged |= _gameDataService->SetSaveSlot(_triggerFileInfo.GetFileName(),
                _launchSaveSlot, gameCode);
        }
    }
    if (launchTracking)
    {
        // full path into a local buffer: _navigatePath belongs to the navigation
        // flow (same construction the favorite/completed toggles use)
        TCHAR fullPath[256];
        BuildCurrentFolderFilePath(_triggerFileInfo.GetFileName(), fullPath,
            sizeof(fullPath) / sizeof(fullPath[0]));
        _gameDataService->RecordLaunch(_triggerFileInfo.GetFileName(), gameCode, fullPath, lastPlayed);
        gameDataChanged = true;
    }
    pload_setCountPlayTime(_appSettingsService->GetAppSettings().launchTracking);
    pload_setExitComboKeys(_appSettingsService->GetAppSettings().exitComboKeys);
    if (gameDataChanged)
        _gameDataService->SaveAsync(_ioTaskQueue);
    _ioTaskQueue->Enqueue([this] (const vu8& cancelRequested)
    {
        u32 t0 = VBlank::GetFrames();
        UpdateLastUsedFilepath();
        u32 t1 = VBlank::GetFrames();
        SetPicoLoaderParams();
        u32 t2 = VBlank::GetFrames();
        LoadCheats();
        u32 t3 = VBlank::GetFrames();
        // one line per launch in /_pico/launches.txt (bounded, see LaunchLog.h): the game, then the steps in frames
        char name[48];
        StringUtil::Copy(name, _triggerFileInfo.GetFileName(), sizeof(name));
        // the copy may end inside a UTF-8 character: drop the part of it
        for (int pos = 0; name[pos]; )
        {
            const u8 lead = (u8)name[pos];
            const int length = lead < 0x80 ? 1 : (lead & 0xE0) == 0xC0 ? 2 : (lead & 0xF0) == 0xE0 ? 3 : 4;
            bool whole = true;
            for (int k = 1; k < length; k++)
                whole &= name[pos + k] != 0;
            if (!whole)
            {
                name[pos] = 0;
                break;
            }
            pos += length;
        }
        char line[160];
        mini_snprintf(line, sizeof(line), "%s | check %u data %u path %u params %u cheats %u total %u | %u lines",
            name, (unsigned)(sLaunchFrameChecked ? sLaunchFrameChecked - sLaunchFrameA : 0),
            (unsigned)(t0 - sLaunchFrameBegin), (unsigned)(t1 - t0), (unsigned)(t2 - t1), (unsigned)(t3 - t2),
            (unsigned)(t3 - sLaunchFrameA), (unsigned)FrameRate::Lines());
        LaunchLog::Append(line);
        return TaskResult<void>::Completed();
    });
}

void RomBrowserController::TryAutoStart()
{
    // B held now (not only at the switch-on) still keeps the launcher up
    if (BootKeys::IsBHeldNow())
        return;
    // the folder of the last game opened with it highlighted, if it is still there
    const FileInfo* game = GetSelectedGame();
    const char* lastUsed = _appSettingsService->GetAppSettings().lastUsedFilePath.GetString();
    const char* lastName = strrchr(lastUsed, '/');
    lastName = lastName ? lastName + 1 : lastUsed;
    if (!game || strcasecmp(game->GetFileName(), lastName) != 0)
        return;
    // on the save it was started on last time, rather than asking
    u32 saveSlot = 0;
    if (game->GetFileType()->UsesLoaderSave())
    {
        const auto* entry = _gameDataService->GetEntry(game->GetFileName());
        saveSlot = entry ? entry->saveSlot : 0;
        if (saveSlot != 0 && !game->AreSaveSlotsIncomplete() && !(game->GetSaveSlots() & (1 << saveSlot)))
            saveSlot = 0;
    }
    _triggerFileInfo = FileInfo(*game);
    _triggerGameCode[0] = 0;
    LaunchSaveSlot(saveSlot);
}

void RomBrowserController::HandleChangeDisplayModeTrigger()
{
    LOG_DEBUG("RomBrowserStateTrigger::ChangeDisplayMode\n");
    // A new layout or filter shows the same folder, so the highlight stays on
    // the file it was on, as long as that file is still in the list.
    char selectedName[256];
    selectedName[0] = 0;
    if (_romBrowserViewModel)
    {
        int selected = _romBrowserViewModel->GetSelectedItem();
        auto& files = _romBrowserViewModel->GetFileInfoManager();
        if (selected >= 0 && (u32)selected < files.GetItemCount())
            strlcpy(selectedName, files.GetItem(selected).GetFileName(), sizeof(selectedName));
    }
    if (_selectAfterRebuild[0] != 0)
    {
        strlcpy(selectedName, _selectAfterRebuild, sizeof(selectedName));
        _selectAfterRebuild[0] = 0;
    }
    _romBrowserViewModel = SharedPtr<RomBrowserViewModel>::MakeShared(this,
        selectedName[0] != 0 ? selectedName : nullptr);
}

void RomBrowserController::HandleGotoSettingsScreenTrigger()
{
    gProcessManager.Goto<SettingsProcess>();
}

void RomBrowserController::UpdateLastUsedFilepath()
{
    f_getcwd(_navigatePath, sizeof(_navigatePath) / sizeof(_navigatePath[0]));
    int idx = strlcat(_navigatePath, "/", sizeof(_navigatePath));
    if (_navigatePath[idx - 2] == '/')
    {
        _navigatePath[idx - 1] = 0;
    }
    strlcat(_navigatePath, _triggerFileInfo.GetFileName(), sizeof(_navigatePath));
    _appSettingsService->GetAppSettings().lastUsedFilePath = _navigatePath;
    _appSettingsService->Save();
}

void RomBrowserController::SetPicoLoaderParams() const
{
    auto loadParams = pload_getLoadParams();
    loadParams->savePath[0] = 0;
    loadParams->arguments[0] = 0;
    loadParams->argumentsLength = 0;
    if (_triggerFileInfo.GetFileType()->TrySetLaunchParameters(loadParams, _navigatePath))
    {
        if (_triggerFileInfo.GetFileType()->UsesLoaderSave())
        {
            // decided by the launch check, before the launch was recorded
            strcpy(loadParams->savePath, _launchSavePath);
        }
        gProcessManager.Goto<PicoLoaderProcess>();
    }
    else
    {
        LOG_FATAL("Failed to set launch parameters.\n");
    }
}

// Picks the save the loader uses: the slot in _launchSaveSlot, where
// saveLocation says. When the saves folder can't be used, the save stays next to the game
// under the same slot's name, so a slot never ends up on another slot's save. The main
// save can be left for the loader to name, as before there were slots. Any other save the
// loader can't be pointed at turns the launch away: it would open the main save. So does
// a game folder that can't be read, whichever save was picked.
RomBrowserController::LaunchRefusal RomBrowserController::ResolveSavePath()
{
    _launchSavePath[0] = 0;
    LaunchRefusal mainSaveInstead = _launchSaveSlot == 0 ? LaunchRefusal::None : LaunchRefusal::SaveNameTooLong;

    // Homebrew and DSiWare get no card save from the loader, so no folder or slot for them either.
    bool headerUnreadable = false;
    if (!NdsRomHeader::UsesCardSave(_triggerFileInfo.GetFastFileRef(), &headerUnreadable))
    {
        return headerUnreadable && _launchSaveSlot != 0 ? LaunchRefusal::RomUnreadable : LaunchRefusal::None;
    }

    // Heap-allocated so they don't live on the io task's stack.
    auto saveFileName = std::make_unique<char[]>(sizeof(_launchSavePath));
    if (!BuildSaveFileName(_triggerFileInfo.GetFileName(), _launchSaveSlot,
        saveFileName.get(), sizeof(_launchSavePath)))
    {
        LOG_ERROR("Save name for slot %d too long\n", _launchSaveSlot);
        return mainSaveInstead;
    }

    // "<game folder>/<file name>", built the same way UpdateLastUsedFilepath builds the
    // rom path the loader gets. That one reads the folder again, so if this read fails
    // the save would be pointed at the root while the game starts from its own folder:
    // the launch is turned away, whichever save was picked
    const u32 gamePathLength = sizeof(_navigatePath) / sizeof(_navigatePath[0]);
    auto gamePath = std::make_unique<TCHAR[]>(gamePathLength);
    const char* fileName = _triggerFileInfo.GetFileName();
    FRESULT folderResult = BuildCurrentFolderFilePath(fileName, gamePath.get(), gamePathLength);
    if (folderResult != FR_OK)
    {
        LOG_ERROR("Couldn't read the game's folder (%d)\n", folderResult);
        // FR_NOT_ENOUGH_CORE: the folder's own path is longer than the buffer, which a
        // shorter folder name fixes, not a card that failed to read
        return folderResult == FR_NOT_ENOUGH_CORE ? LaunchRefusal::FolderPathTooLong
            : LaunchRefusal::RomUnreadable;
    }
    u32 pathLength = strlen(gamePath.get());
    u32 fileNameLength = strlen(fileName);
    u32 folderLength = pathLength - fileNameLength;
    if (pathLength <= fileNameLength || gamePath[folderLength - 1] != '/' ||
        strcmp(&gamePath[folderLength], fileName) != 0)
    {
        LOG_ERROR("Unexpected launch path\n");
        return mainSaveInstead;
    }

    if (_appSettingsService->GetAppSettings().saveLocation == SaveLocation::SavesFolder &&
        SetSavesFolderPath(_launchSavePath, gamePath.get(), folderLength, saveFileName.get()))
    {
        return LaunchRefusal::None;
    }

    // Slot 0 next to the game is what the loader picks on its own, so the path stays empty
    // and the loader keeps naming it, exactly as before there were slots.
    _launchSavePath[0] = 0;
    if (_launchSaveSlot == 0)
    {
        return LaunchRefusal::None;
    }
    // "<game folder>/" + save name + terminator
    if (folderLength + strlen(saveFileName.get()) + 1 > sizeof(_launchSavePath))
    {
        LOG_ERROR("Save path for slot %d too long\n", _launchSaveSlot);
        return LaunchRefusal::SaveNameTooLong;
    }
    memcpy(_launchSavePath, gamePath.get(), folderLength);
    strcpy(&_launchSavePath[folderLength], saveFileName.get());
    return LaunchRefusal::None;
}

// Points the loader at "<game folder>/saves/<save name>", creating the saves folder.
// Returns false, so the save stays next to the game as the loader keeps it on its own,
// when the folder can't be made or the path would not fit: a truncated path would point
// the loader at another file, and a save must never end up somewhere unexpected.
bool RomBrowserController::SetSavesFolderPath(char* savePath, const TCHAR* gamePath,
    u32 folderLength, const char* saveFileName) const
{
    u32 saveFileNameLength = strlen(saveFileName);
    // "<game folder>/" + "saves/" + save name + terminator
    if (folderLength + 6 + saveFileNameLength + 1 > sizeof(_launchSavePath))
    {
        LOG_ERROR("Save path too long, keeping the save next to the game\n");
        return false;
    }

    memcpy(savePath, gamePath, folderLength);
    savePath[folderLength] = 0;
    strcat(savePath, "saves");

    // Create first and look only when something is already there: a folder that exists
    // must be recognised even if one read of the card fails, or the loader would start a
    // second save next to the game while the real one sits in the folder.
    FRESULT mkdirResult = f_mkdir(savePath);
    if (mkdirResult == FR_EXIST)
    {
        FILINFO folderInfo;
        if (f_stat(savePath, &folderInfo) != FR_OK || !(folderInfo.fattrib & AM_DIR))
        {
            LOG_ERROR("%s is not a usable folder, keeping the save next to the game\n", savePath);
            return false;
        }
    }
    else if (mkdirResult != FR_OK)
    {
        LOG_ERROR("Couldn't create %s (%d), keeping the save next to the game\n", savePath, mkdirResult);
        return false;
    }

    strcat(savePath, "/");
    strcat(savePath, saveFileName);

    // The save that is already there decides. One in the folder is used as it is. One still
    // next to the game is moved in: moved, not copied, so there is a single save to trust,
    // and nothing is ever deleted. If the move fails, the game keeps the save next to it.
    // Each slot's save goes through this on its own, the first time that slot is launched.
    FILINFO saveInfo;
    if (f_stat(savePath, &saveInfo) == FR_OK)
    {
        return true;
    }
    char oldPath[sizeof(_launchSavePath)];
    memcpy(oldPath, gamePath, folderLength);
    strcpy(&oldPath[folderLength], saveFileName);
    if (f_stat(oldPath, &saveInfo) != FR_OK)
    {
        return true; // a new game: the loader creates the save in the folder
    }
    FRESULT renameResult = f_rename(oldPath, savePath);
    if (renameResult == FR_EXIST)
    {
        return true; // the folder has a save after all: it wins, as above
    }
    if (renameResult != FR_OK)
    {
        LOG_ERROR("Couldn't move %s into the saves folder (%d), keeping it next to the game\n",
            oldPath, renameResult);
        return false;
    }
    return true;
}

void RomBrowserController::LoadCheats() const
{
    auto cheats = _cheatRepository->GetCheatsForGame(_triggerFileInfo.GetFastFileRef());
    auto cheatData = PicoLoaderCheatDataFactory().CreateCheatData(cheats);
    pload_setCheatData(cheatData);
}

// ---------------------------------------------------------------------------------------
// Manuals and save copies, both from the Y menu

static bool isManualPicture(const char* name)
{
    const char* dot = strrchr(name, '.');
    if (!dot || name[0] == '.')
        return false;
    dot++;
    return !strcasecmp(dot, "png") || !strcasecmp(dot, "jpg") || !strcasecmp(dot, "jpeg") || !strcasecmp(dot, "bmp");
}

/// @brief Whether folder holds a picture; the menu's check runs on the main thread,
///        so it stops at the first one.
static bool folderHasPicture(const char* folder)
{
    static DIR sDir;
    static FILINFO sInfo;
    if (f_opendir(&sDir, folder) != FR_OK)
        return false;
    bool found = false;
    while (!found && f_readdir(&sDir, &sInfo) == FR_OK && sInfo.fname[0])
    {
        if (!(sInfo.fattrib & (AM_DIR | AM_HID | AM_SYS)) && isManualPicture(sInfo.fname))
            found = true;
    }
    f_closedir(&sDir);
    return found;
}

bool RomBrowserController::FindManualOfSelected()
{
    _manualPath[0] = 0;
    const FileInfo* game = GetSelectedGame();
    if (!game)
        return false;
    // by the file name first, so two dumps of one game can have their own, then by code
    const char* fileName = game->GetFileName();
    const char* extension = strrchr(fileName, '.');
    u32 baseLength = extension ? extension - fileName : strlen(fileName);
    // mini-printf has no precision, so the folder is put together by hand
    static constexpr char kManuals[] = "/_pico/manuals/";
    char folder[sizeof(_manualPath)];
    constexpr u32 prefixLength = sizeof(kManuals) - 1;
    if (prefixLength + baseLength + 2 < sizeof(folder))
    {
        memcpy(folder, kManuals, prefixLength);
        memcpy(folder + prefixLength, fileName, baseLength);
        folder[prefixLength + baseLength] = 0;
        if (folderHasPicture(folder))
        {
            mini_snprintf(_manualPath, sizeof(_manualPath), "%s/", folder);
            return true;
        }
    }
    const char* gameCode = FindGameCode(_romBrowserViewModel->GetSelectedItem());
    if (gameCode && strlen(gameCode) >= 4)
    {
        memcpy(folder, kManuals, prefixLength);
        memcpy(folder + prefixLength, gameCode, 4);
        folder[prefixLength + 4] = 0;
        if (folderHasPicture(folder))
        {
            mini_snprintf(_manualPath, sizeof(_manualPath), "%s/", folder);
            return true;
        }
    }
    return false;
}

void RomBrowserController::OpenManual()
{
    if (_manualPath[0] == 0)
        return;
    _stateMachine.Fire(RomBrowserStateTrigger::HideMenu);
    _ioTaskQueue->Enqueue([this] (const vu8& cancelRequested)
    {
        // a path ending in '/' opens the folder's first picture; L and R turn the pages.
        // Coming back, the browser opens where it was, on the game
        ViewerProcess::SetPath(_manualPath);
        gProcessManager.Goto<ViewerProcess>();
        return TaskResult<void>::Completed();
    });
}

bool RomBrowserController::BuildSavePathOfTrigger(u32 slot, char* path, u32 pathLength,
    char* saveName, u32 saveNameLength)
{
    if (!BuildSaveFileName(_triggerFileInfo.GetFileName(), slot, saveName, saveNameLength))
        return false;
    u32 oldSlot = _launchSaveSlot;
    _launchSaveSlot = slot;
    LaunchRefusal refusal = ResolveSavePath();
    _launchSaveSlot = oldSlot;
    if (refusal != LaunchRefusal::None)
        return false;
    if (_launchSavePath[0] != 0)
        return StringUtil::Copy(path, _launchSavePath, pathLength), true;
    // empty: the loader names it next to the game
    return BuildCurrentFolderFilePath(saveName, path, pathLength) == FR_OK;
}

u32 RomBrowserController::FindSaveBackupsOfSelected()
{
    _backupCount = 0;
    const FileInfo* game = GetSelectedGame();
    if (!game || !game->GetFileType()->UsesLoaderSave())
        return 0;
    u16 saveSlots = game->GetSaveSlots() | 1;
    char saveName[FF_LFN_BUF + 8];
    SaveBackup::Entry found[SaveBackup::kKeep + 2];
    for (u32 slot = 0; slot <= IGameDataService::kMaxSaveSlot; slot++)
    {
        if (!(saveSlots & (1 << slot)))
            continue;
        if (!BuildSaveFileName(game->GetFileName(), slot, saveName, sizeof(saveName)))
            continue;
        u32 count = SaveBackup::List(saveName, found, SaveBackup::kKeep + 2);
        for (u32 i = 0; i < count; i++)
        {
            // newest first across every save
            u32 at = 0;
            while (at < _backupCount && strcmp(_backups[at].stamp, found[i].stamp) >= 0)
                at++;
            if (at >= kMaxListedBackups)
                continue;
            u32 last = _backupCount < kMaxListedBackups ? _backupCount : kMaxListedBackups - 1;
            for (u32 j = last; j > at; j--)
            {
                _backups[j] = _backups[j - 1];
                _backupSlots[j] = _backupSlots[j - 1];
            }
            _backups[at] = found[i];
            _backupSlots[at] = slot;
            if (_backupCount < kMaxListedBackups)
                _backupCount++;
        }
    }
    return _backupCount;
}

void RomBrowserController::ShowSaveBackups()
{
    const FileInfo* game = GetSelectedGame();
    if (!game || _backupCount == 0)
        return;
    _triggerFileInfo = FileInfo(*game);
    _savePickerForBackups = true;
    _stateMachine.Fire(RomBrowserStateTrigger::ShowSavePicker);
}

void RomBrowserController::PostToast(const char* text)
{
    StringUtil::Copy(_toastText, text, sizeof(_toastText));
    _toastPending = true;
}

void RomBrowserController::RestoreSaveBackup(u32 index)
{
    if (index >= _backupCount)
        return;
    static char sStamp[SaveBackup::kStampLength + 1];
    static char sNow[SaveBackup::kStampLength + 1];
    static u32 sSlot;
    StringUtil::Copy(sStamp, _backups[index].stamp, sizeof(sStamp));
    SaveBackup::FormatNowStamp(sNow);
    sSlot = _backupSlots[index];
    _stateMachine.Fire(RomBrowserStateTrigger::HideSavePicker);
    _ioTaskQueue->Enqueue([this] (const vu8& cancelRequested)
    {
        // heap, not the io thread's stack
        auto path = std::make_unique<char[]>(sizeof(_launchSavePath));
        auto saveName = std::make_unique<char[]>(FF_LFN_BUF + 8);
        bool ok = BuildSavePathOfTrigger(sSlot, path.get(), sizeof(_launchSavePath),
                saveName.get(), FF_LFN_BUF + 8) &&
            SaveBackup::Restore(path.get(), saveName.get(), sStamp, sNow);
        char text[48];
        if (ok)
        {
            // "YYYYMMDD-HHMM" as "DD/MM HH:MM", the dates the recents list uses
            mini_snprintf(text, sizeof(text), "Save restored: %c%c/%c%c %c%c:%c%c",
                sStamp[6], sStamp[7], sStamp[4], sStamp[5], sStamp[9], sStamp[10], sStamp[11], sStamp[12]);
        }
        else
        {
            mini_snprintf(text, sizeof(text), "Unable to restore the save");
        }
        PostToast(text);
        return TaskResult<void>::Completed();
    });
}
