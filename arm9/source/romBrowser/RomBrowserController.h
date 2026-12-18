#pragma once
#include <memory>
#include "core/SharedPtr.h"
#include "SdFolder.h"
#include "viewModels/RomBrowserViewModel.h"
#include "RomBrowserStateMachine.h"
#include "core/task/TaskQueue.h"
#include <string>
#include <vector>
#include "IRomBrowserController.h"
#include "CoverRepository.h"
#include "IconRepository.h"
#include "BannerRepository.h"
#include "FileType/ExtensionFileTypeProvider.h"
#include "services/settings/IAppSettingsService.h"
#include "cheats/ICheatRepository.h"
#include "services/saveBackup/SaveBackup.h"
#include "gbaMode/GbaBoot.h"

class RomBrowserController : public IRomBrowserController
{
public:
    RomBrowserController(IAppSettingsService* appSettingsService,
        IGameDataService* gameDataService, IBgmService* bgmService,
        TaskQueueBase* ioTaskQueue, TaskQueueBase* bgTaskQueue);

    void NavigateUp() override
    {
        // from a root there is nowhere to go: no reload of it
        const TCHAR* p = _cwdPath;
        const TCHAR* colon = strchr(p, ':');
        if (colon)
            p = colon + 1;
        if (!*p || (p[0] == '/' && !p[1]))
            return;
        NavigateToPath("..");
    }

    void NavigateToPath(const TCHAR* name) override;
    void LaunchFile(const FileInfo& fileInfo, const char* gameCode) override;
    void LaunchRandomGame() override;
    void LaunchSaveSlot(u32 saveSlot) override;
    void HideSavePicker() override;
    bool SelectedHasSaveSlots() const override;
    u32 FindNewSaveSlotOfSelected() const override;
    void LaunchSelectedOnSaveSlot(u32 saveSlot) override;
    PicoLoaderGameLanguage GetGameLanguageOfSelected() const override;
    u32 GetGameLanguageMaskOfSelected() const override;
    void SetGameLanguageOfSelected(PicoLoaderGameLanguage gameLanguage) override;
    void ToggleFavorite(const FileInfo& fileInfo, const char* gameCode) override;
    void ToggleCompleted(const FileInfo& fileInfo, const char* gameCode) override;
    void ToggleFavoritesFilter() override;
    bool IsFavoritesFilterEnabled() const override { return _favoritesFilter; }
    void ToggleCompletedFilter() override;
    bool IsCompletedFilterEnabled() const override { return _completedFilter; }
    void ShowGameInfo(const FileInfo& fileInfo) override;
    void ShowCheatsOfSelected() override;
    bool FindManualOfSelected() override;
    void OpenManual() override;
    u32 FindSaveBackupsOfSelected() override;
    void ShowSaveBackups() override;
    bool IsSavePickerForBackups() const override { return _savePickerForBackups; }
    u32 GetSaveBackupCount() const override { return _backupCount; }
    const char* GetSaveBackupStamp(u32 index) const override { return _backups[index].stamp; }
    u32 GetSaveBackupSize(u32 index) const override { return _backups[index].size; }
    u32 GetSaveBackupSlot(u32 index) const override { return _backupSlots[index]; }
    void RestoreSaveBackup(u32 index) override;
    bool IsGbaSupported() const override;
    const char* GetGbaCartTitle() const override { return _gbaCart.present ? _gbaCart.title : nullptr; }
    void RequestGbaBoot() override { _gbaBootRequested = true; }
    bool TakeGbaBootRequest() override
    {
        bool requested = _gbaBootRequested;
        _gbaBootRequested = false;
        return requested;
    }
    bool IsGbaBottomScreen() const override;
    void SetGbaBottomScreen(bool bottom) override;
    int GetScreenSaverMinutes() const override;
    void SetScreenSaverMinutes(int minutes) override;
    bool IsBootIntroEnabled() const override;
    void SetBootIntroEnabled(bool enabled) override;
    const char* TakeToast() override
    {
        if (!_toastPending)
            return nullptr;
        _toastPending = false;
        return _toastText;
    }
    /// @brief Moves the browser to the next layout, for SELECT, and saves it.
    /// @return The name of the new layout, for a toast.
    const char* CycleLayout();
    void HideGameInfo() override;
    void ShowDisplaySettings() override;
    void HideDisplaySettings() override;
    void ShowRecents() override;
    void HideRecents() override;
    void ShowFavorites() override;
    void HideFavorites() override;
    void ShowStatistics() override;
    void HideStatistics() override;
    void ShowMenu() override;
    void HideMenu() override;
    void ShowAbout() override;
    void HideAbout() override;
    bool CanDeleteSelected() const override;
    void RequestDeleteSelected() override;
    void CancelDelete() override;
    void ConfirmDelete() override;
    const char* GetDeleteRomFileName() const override { return _deleteRomFileName; }
    const char* GetDeleteSaveFileName() const override
    {
        return !_deleteHasSave ? "" : _deleteSaveInFolder ? _deleteFolderSaveFileName : _deleteSaveFileName;
    }
    bool DeleteKeepsSave() const override { return _deleteKeepsSave; }
    u32 GetDeleteExtraSaveCount() const override { return _deleteExtraSaveCount; }
    void GotoSettingsScreen() override;
    void ShowGlobalSettings() override;
    void HideGlobalSettings() override;
    int GetRefreshLevel() const override;
    void SetRefreshLevel(int level) override;
    bool IsAutoStartEnabled() const override;
    void SetAutoStartEnabled(bool enabled) override;
    bool IsKeySoundsEnabled() const override;
    void SetKeySoundsEnabled(bool enabled) override;
    int GetAnimSpeed() const override { return _appSettingsService->GetAppSettings().animSpeed; }
    void SetAnimSpeed(int speed) override
    {
        _appSettingsService->GetAppSettings().animSpeed = (u8)(speed < 0 ? 0 : speed > 4 ? 4 : speed);
        SaveAppSettingsAsync();
    }
    bool IsAnimEnabled() const override { return _appSettingsService->GetAppSettings().uiAnim; }
    void SetAnimEnabled(bool enabled) override
    {
        _appSettingsService->GetAppSettings().uiAnim = enabled;
        SaveAppSettingsAsync();
    }
    bool IsShowHiddenGamesEnabled() const override;
    void SetShowHiddenGamesEnabled(bool enabled) override;
    int GetClassicTheme() const override;
    void SetClassicTheme(int index) override;
    bool IsInfoPanelEnabled() const override { return _appSettingsService->GetAppSettings().infoPanel; }
    void SetInfoPanelEnabled(bool enabled) override;
    int GetFontSize() const override { return _appSettingsService->GetAppSettings().fontSize; }
    void SetFontSize(int px) override
    {
        _appSettingsService->GetAppSettings().fontSize = px;
        _appSettingsService->Save();
    }
    bool IsShowUnknownFilesEnabled() const override;
    void SetShowUnknownFilesEnabled(bool enabled) override;
    bool IsSelectedHidden() const override;
    void ToggleHiddenOfSelected() override;
    void GotoGbaSlot() override;
    void GotoGbaTool(int tool) override;
    int GetGbaBacklight() const override;
    void SetGbaBacklight(int level) override;
    bool GetGbaFlag(int which) const override;
    void SetGbaFlag(int which, bool on) override;
    BrowserPage GetPage() const override { return _page; }
    void SetPage(BrowserPage page) override;
    void NextPage() override;
    void PreviousPage() override;
    bool IsPageAvailable(BrowserPage page) const override;
    void ShowFileMenu() override;
    void HideFileMenu() override;
    bool CanUseFileMenu() const override;
    bool IsMultiSelect() const override { return _multiSelect; }
    void SetMultiSelect(bool multiSelect) override;
    void ToggleMark(const char* name) override;
    void MarkAll() override;
    void ClearMarks() override;
    u32 GetMarkedCount() const override { return (u32)_marked.size(); }
    bool IsMarked(const char* name) const override
    {
        for (const auto& marked : _marked)
            if (marked == name)
                return true;
        return false;
    }
    const TCHAR* GetCurrentPath() const override { return _cwdPath; }
    u32 GetTargetCount() const override;
    bool IsTargetAGame() const override;
    void CopyToClipboard(bool cut) override;
    u32 GetClipboardCount() const override { return (u32)gFileClipboard.items.size(); }
    void RunFileAction(FileAction action) override;
    FileJob* GetFileJob() override { return _fileJob.get(); }

    void Update() override;
    /// @brief Writes the browser's state into the debug probe (probe/DebugProbe.h), once a frame.
    void UpdateDebugProbe();
    /// @brief Starts a game data save that was waiting for the one before it.
    void SavePendingGameData();

    void NotifyBigStepJump() override { _bigStepJumpPending = true; }
    bool ConsumeBigStepJump() override
    {
        bool pending = _bigStepJumpPending;
        _bigStepJumpPending = false;
        return pending;
    }

    const SdFolder& GetSdFolder() const override { return *_sdFolder; }

    const RomBrowserStateMachine& GetStateMachine() const override { return _stateMachine; }

    const SharedPtr<RomBrowserViewModel>& GetRomBrowserViewModel() override { return _romBrowserViewModel; }

    TaskQueueBase* GetIoTaskQueue() const override { return _ioTaskQueue; }
    TaskQueueBase* GetBgTaskQueue() const override { return _bgTaskQueue; }
    const ICoverRepository& GetCoverRepository() const override { return *_coverRepository; }
    const IIconRepository& GetIconRepository() const override { return *_iconRepository; }
    const IBannerRepository& GetBannerRepository() const override { return *_bannerRepository; }
    const ICheatRepository& GetCheatRepository() const override { return *_cheatRepository; }
    IGameDataService* GetGameDataService() override { return _gameDataService; }

    void SetRomBrowserDisplaySettings(const RomBrowserDisplaySettings& romBrowserDisplaySettings) override;

    int GetBacklightLevel() const override
    {
        return _appSettingsService->GetAppSettings().backlightLevel;
    }

    void SetBacklightLevel(int level) override;
    bool HasBacklightLevels() const override;

    const RomBrowserDisplaySettings& GetRomBrowserDisplaySettings() const override
    {
        return _appSettingsService->GetAppSettings().romBrowserDisplaySettings;
    }

    SaveLocation GetSaveLocation() const override
    {
        return _appSettingsService->GetAppSettings().saveLocation;
    }

    virtual const FileInfo& GetTriggerFileInfo() const override { return _triggerFileInfo; }

    /// @brief What the toast says when the last launch was turned away.
    const char* GetLaunchRefusedText() const { return _launchRefusedText; }

private:
    /// @brief Why the game about to launch is turned away.
    enum class LaunchRefusal : u8
    {
        None,
        /// @brief The emulator or reader a file association opens the file with isn't on the SD card.
        ApplicationMissing,
        /// @brief A DSi-only game on a DS or DS Lite.
        DsiOnly,
        /// @brief The path of the chosen save doesn't fit, so the loader would open the main save.
        SaveNameTooLong,
        /// @brief The rom header or its folder can't be read, so it isn't known where the
        ///        chosen save goes.
        RomUnreadable,
        /// @brief The game's folder path is too long to read back, so no save can be
        ///        pointed at.
        FolderPathTooLong
    };

    IAppSettingsService* _appSettingsService;
    IGameDataService* _gameDataService;
    IBgmService* _bgmService;
    std::unique_ptr<FileJob> _fileJob;
    void BeginGbaLaunch();
    TaskQueueBase* _ioTaskQueue;
    TaskQueueBase* _bgTaskQueue;
    bool _favoritesFilter = false;
    bool _completedFilter = false;
    /// @brief Set in the Start state when the last game is to start once its folder shows.
    bool _autoStartPending = false;
    /// @brief The file to highlight after the next list rebuild, when the highlighted
    ///        one is leaving the list (a game just hidden); empty otherwise.
    TCHAR _selectAfterRebuild[256] = "";
    void TryAutoStart();
    bool _bigStepJumpPending = false;
    TCHAR _triggerGameCode[8];

    void FormatNowDateTime(TCHAR* buffer, u32 bufferLength) const;
    /// @brief Full path of a file in the current folder (f_getcwd + name).
    /// @return What f_getcwd returned. When it isn't FR_OK the buffer holds "/" + name.
    FRESULT BuildCurrentFolderFilePath(const char* fileName,
        TCHAR* buffer, u32 bufferLength) const;
    /// @brief Which saves of the rom in the current folder are on the card, bit N for
    ///        "<name>.savN", looking each one up. Slot 0 is not looked for.
    u16 FindSaveSlotsOnCard(const char* romFileName) const;
    TCHAR _deleteRomFileName[256];
    TCHAR _deleteSaveFileName[256];
    /// @brief "saves/<name>.sav", or empty when the saves folder setting does not apply.
    TCHAR _deleteFolderSaveFileName[256];
    bool _deleteHasSave = false;
    /// @brief Whether the save shown in the dialog is the one in the saves folder.
    bool _deleteSaveInFolder = false;
    /// @brief Whether the save stays when the game goes, see RequestDeleteSelected.
    bool _deleteKeepsSave = false;
    /// @brief Whether the slot saves (.sav1 to .sav9) go with the game. Only for games
    ///        the loader keeps the save of, since only those have slots.
    bool _deleteSaveSlots = false;
    /// @brief How many slot saves were found, for the dialog's wording only.
    u32 _deleteExtraSaveCount = 0;
    volatile bool _deleteCompleted = false;

    std::unique_ptr<SdFolder> _sdFolder;
    SharedPtr<RomBrowserViewModel> _romBrowserViewModel;
    std::unique_ptr<SdFolder> _newSdFolder;
    RomBrowserStateMachine _stateMachine;
    TCHAR _navigatePath[256];
    /// @brief The page of the main screen, and where each of them was left (empty: never
    ///        left, so its first folder).
    BrowserPage _page = BrowserPage::NdsSd;
    TCHAR _pagePaths[(int)BrowserPage::Count][256] = {};
    /// @brief The folder shown, as the io thread read it after the last navigation.
    TCHAR _cwdPath[256] = "";
    /// @brief Marked items (names in the folder shown) and whether A marks instead of opening.
    std::vector<std::string> _marked;
    bool _multiSelect = false;
    /// @brief The full paths an action is about.
    std::vector<std::string> GetTargetPaths() const;
    const FileInfo* GetSelectedItem() const;
    /// @brief The GBA card is given back on the next navigation (the GBA page was left).
    bool _gbaUnmountPending = false;
    /// @brief The games marked favorite, as a listing of the DS card's root: each one's name is
    ///        its path from the root.
    std::unique_ptr<SdFolder> CreateFavoritesFolder();
    /// @brief The games of the Supercard's NOR flash, listed from the firmware's table.
    std::unique_ptr<SdFolder> CreateNorFolder();
    /// @brief The folder or page the navigation is about to read is not a folder of the DS
    ///        card: "fav:" and "nor:" are listings of their own, "gba:" the Supercard's card.
    bool PrepareVirtualPage(const TCHAR* path);
    TCHAR* _navigateFileName;
    /// @brief Entry the next listing should land on, when it is not part of
    ///        _navigatePath. Used when going up a folder: the parent listing
    ///        preselects the folder just left instead of its first entry.
    TCHAR _navigateSelectName[256];
    FileInfo _triggerFileInfo;
    QueueTask<void> _navigateTask;
    /// @brief Finds out, on the io thread, whether the game about to launch can start, and
    ///        where its save goes.
    QueueTask<void> _launchCheckTask;
    /// @brief The answer, written by the task before it completes.
    volatile LaunchRefusal _launchRefusal = LaunchRefusal::None;
    /// @brief Save slot of the game being launched, set on the main thread before the
    ///        io task that builds the save path starts.
    u32 _launchSaveSlot = 0;
    /// @brief Save path for the loader, written by the launch check. Empty when the loader
    ///        names the save itself.
    char _launchSavePath[sizeof(pload_params_t::savePath)];
    char _launchRefusedText[40] = "";
    /// @brief Whether the card's Pico Loader can set a game's language (API 4), read once on
    ///        the io thread after the first listing shows. False until then.
    volatile bool _loaderSetsGameLanguage = false;
    bool _loaderApiVersionQueued = false;
    bool _saveSettingsPending = false;
    std::unique_ptr<CoverRepository> _coverRepository;
    std::unique_ptr<IconRepository> _iconRepository;
    std::unique_ptr<BannerRepository> _bannerRepository;
    ExtensionFileTypeProvider _fileTypeProvider;
    std::unique_ptr<ICheatRepository> _cheatRepository;

    void HandleTrigger();
    void HandleNavigateTrigger();
    void HandleFolderLoadDoneTrigger();
    void BackfillFavoritePaths();
    void HandleLaunchTrigger();
    /// @brief The highlighted entry when it is a game, which is what the menu acts on.
    const FileInfo* GetSelectedGame() const;
    /// @brief The game code of an entry of the folder, when its file info is loaded.
    const char* FindGameCode(int index) const;
    /// @brief On a DS or DS Lite, an nds file may be a DSi-only game that can't run there.
    bool IsDsiOnlyCheckNeeded() const;
    /// @brief Records the launch and hands the game to the loader.
    void BeginLaunch();
    void HandleChangeDisplayModeTrigger();
    void HandleGotoSettingsScreenTrigger();
    void UpdateLastUsedFilepath();
    void SetPicoLoaderParams() const;
    /// @brief Writes the save path for the game being launched to _launchSavePath.
    LaunchRefusal ResolveSavePath();
    bool SetSavesFolderPath(char* savePath, const TCHAR* gamePath, u32 folderLength,
        const char* saveFileName) const;
    /// @brief Deletes one save of the game being deleted, the one in the saves folder first.
    static void DeleteSave(const char* folderSaveFileName, const char* saveFileName);
    void LoadCheats() const;
    /// @brief The whole path of the save slot uses for the game in _triggerFileInfo,
    ///        and its file name. Sets _launchSaveSlot and _launchSavePath on the way.
    bool BuildSavePathOfTrigger(u32 slot, char* path, u32 pathLength, char* saveName, u32 saveNameLength);
    void PostToast(const char* text);
    void SaveAppSettingsAsync();

    GbaCartInfo _gbaCart;
    bool _gbaBootRequested = false;

    static constexpr u32 kMaxListedBackups = 10;
    SaveBackup::Entry _backups[kMaxListedBackups];
    u8 _backupSlots[kMaxListedBackups];
    u32 _backupCount = 0;
    bool _savePickerForBackups = false;
    /// @brief "YYYYMMDD-HHMM" of the launch, read on the main thread for the io task's copy.
    char _launchStamp[SaveBackup::kStampLength + 1] = "";
    char _manualPath[256] = "";
    char _toastText[48] = "";
    volatile bool _toastPending = false;
};
