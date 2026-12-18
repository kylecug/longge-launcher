#pragma once
#include "BrowserPage.h"
#include "fileOps/FileAction.h"
#include "fileOps/FileJob.h"
#include "core/SharedPtr.h"
#include "services/settings/AppSettings.h"
#include "picoLoader7.h"

class SdFolder;
class RomBrowserStateMachine;
class RomBrowserViewModel;
class FileInfo;
class TaskQueueBase;
class ICoverRepository;
class IIconRepository;
class IBannerRepository;
class ICheatRepository;
class IGameDataService;
class IBgmService;

class IRomBrowserController
{
public:
    virtual ~IRomBrowserController() = 0;

    virtual void NavigateUp() = 0;
    virtual void NavigateToPath(const TCHAR* name) = 0;
    /// @brief gameCode is the file's internal game code when the caller has
    ///        it loaded, or nullptr; it keys the game's persisted data. A DS game
    ///        with saves besides its main one opens the save picker instead.
    virtual void LaunchFile(const FileInfo& fileInfo, const char* gameCode = nullptr) = 0;
    virtual void LaunchRandomGame() = 0;
    /// @brief Launches the game the save picker shows with one of its saves: 0 for
    ///        the main one, 1 to IGameDataService::kMaxSaveSlot for the others.
    virtual void LaunchSaveSlot(u32 saveSlot) = 0;
    virtual void HideSavePicker() = 0;
    /// @brief Whether the highlighted entry is a DS game, the only kind with extra saves.
    virtual bool SelectedHasSaveSlots() const = 0;
    /// @brief The save the menu's "New save" would start the highlighted game on: the
    ///        lowest of 1 to IGameDataService::kMaxSaveSlot not on the card, or 0 when the
    ///        entry is not a DS game or all of them are taken. Looks on the card when the
    ///        saves folder wasn't read to its end.
    virtual u32 FindNewSaveSlotOfSelected() const = 0;
    /// @brief Launches the highlighted game with that save, as the save picker would.
    virtual void LaunchSelectedOnSaveSlot(u32 saveSlot) = 0;
    /// @brief The language the highlighted DS game starts in.
    virtual PicoLoaderGameLanguage GetGameLanguageOfSelected() const = 0;
    /// @brief The languages the loader lets the highlighted DS game start in, bit N for
    ///        PicoLoaderGameLanguage N, or 0 without a game code or with a loader that
    ///        can't set a language.
    virtual u32 GetGameLanguageMaskOfSelected() const = 0;
    virtual void SetGameLanguageOfSelected(PicoLoaderGameLanguage gameLanguage) = 0;
    virtual void ToggleFavorite(const FileInfo& fileInfo, const char* gameCode = nullptr) = 0;
    virtual void ToggleCompleted(const FileInfo& fileInfo, const char* gameCode = nullptr) = 0;
    virtual void ToggleFavoritesFilter() = 0;
    virtual bool IsFavoritesFilterEnabled() const = 0;
    virtual void ToggleCompletedFilter() = 0;
    virtual bool IsCompletedFilterEnabled() const = 0;
    virtual void ShowGameInfo(const FileInfo& fileInfo) = 0;
    /// @brief Opens the cheats of the selected game; does nothing on anything else.
    virtual void ShowCheatsOfSelected() = 0;
    /// @brief Looks for the highlighted game's manual: a folder of pictures in
    ///        /_pico/manuals named like the game's file (without extension) or
    ///        its game code. Reads the card.
    virtual bool FindManualOfSelected() = 0;
    /// @brief Opens the manual FindManualOfSelected found in the picture viewer.
    virtual void OpenManual() = 0;
    /// @brief Lists the copies of the highlighted game's saves, newest first.
    ///        Reads the card. Returns how many there are.
    virtual u32 FindSaveBackupsOfSelected() = 0;
    /// @brief Opens the list FindSaveBackupsOfSelected made, to restore one.
    virtual void ShowSaveBackups() = 0;
    /// @brief Whether the save picker lists copies to restore instead of saves to start.
    virtual bool IsSavePickerForBackups() const = 0;
    virtual u32 GetSaveBackupCount() const = 0;
    /// @brief "YYYYMMDD-HHMM" of copy index.
    virtual const char* GetSaveBackupStamp(u32 index) const = 0;
    virtual u32 GetSaveBackupSize(u32 index) const = 0;
    virtual u32 GetSaveBackupSlot(u32 index) const = 0;
    /// @brief Writes copy index over its save, keeping the save it replaces as a copy.
    virtual void RestoreSaveBackup(u32 index) = 0;
    /// @brief A message for the toast, once; nullptr when there is none.
    virtual const char* TakeToast() = 0;
    virtual void HideGameInfo() = 0;
    virtual void ShowDisplaySettings() = 0;
    virtual void HideDisplaySettings() = 0;
    virtual void ShowRecents() = 0;
    virtual void HideRecents() = 0;
    virtual void ShowFavorites() = 0;
    virtual void HideFavorites() = 0;
    virtual void ShowStatistics() = 0;
    virtual void HideStatistics() = 0;
    /// @brief The menu behind the app bar's "more" button.
    virtual void ShowMenu() = 0;
    virtual void HideMenu() = 0;
    /// @brief The about sheet, reached from the menu.
    virtual void ShowAbout() = 0;
    virtual void HideAbout() = 0;
    /// @brief Whether the highlighted entry can be deleted at all. Folders and
    ///        support files cannot, so the app bar dims its delete button rather
    ///        than offering one that does nothing.
    virtual bool CanDeleteSelected() const = 0;
    virtual void RequestDeleteSelected() = 0;
    virtual void CancelDelete() = 0;
    virtual void ConfirmDelete() = 0;
    /// @brief File that will be deleted. Deliberately a dedicated buffer, NOT
    ///        _triggerFileInfo: the launch flows overwrite that one, and a
    ///        delete must never act on anything but the file the user saw.
    virtual const char* GetDeleteRomFileName() const = 0;
    /// @brief Save file that goes with the game, empty when there is none. It is
    ///        deleted along with the game unless DeleteKeepsSave says it stays.
    ///        Valid while the delete confirmation is shown.
    virtual const char* GetDeleteSaveFileName() const = 0;
    /// @brief Whether deleting the game leaves its save alone, as for a rom an
    ///        emulator runs. Valid while the delete confirmation is shown.
    virtual bool DeleteKeepsSave() const = 0;
    /// @brief How many save slot files (.sav1 to .sav9) go with the game, on top of
    ///        the save GetDeleteSaveFileName names. Valid while the delete
    ///        confirmation is shown.
    virtual u32 GetDeleteExtraSaveCount() const = 0;
    virtual void GotoSettingsScreen() = 0;
    /// @brief Opens and closes the settings sheet START brings up.
    virtual void ShowGlobalSettings() = 0;
    virtual void HideGlobalSettings() = 0;
    /// @brief The experimental 75 Hz refresh rate (see FrameRate), saved at once.
    virtual int GetRefreshLevel() const = 0;
    virtual void SetRefreshLevel(int level) = 0;
    /// @brief Starting the last game when the launcher starts, saved at once.
    virtual bool IsAutoStartEnabled() const = 0;
    virtual void SetAutoStartEnabled(bool enabled) = 0;
    /// @brief Key sounds, saved at once.
    virtual bool IsKeySoundsEnabled() const = 0;
    virtual void SetKeySoundsEnabled(bool enabled) = 0;
    /// @brief The animation speed (0 to 4, SuperFW's) and the switch of the animations.
    virtual int GetAnimSpeed() const = 0;
    virtual void SetAnimSpeed(int speed) = 0;
    virtual bool IsAnimEnabled() const = 0;
    virtual void SetAnimEnabled(bool enabled) = 0;
    /// @brief Whether hidden games show in the list. Changing it rebuilds the list and
    ///        closes the settings sheet.
    virtual bool IsShowHiddenGamesEnabled() const = 0;
    virtual void SetShowHiddenGamesEnabled(bool enabled) = 0;
    /// @brief The colours of the classic screen (see classicUi/ClassicColors.h).
    virtual int GetClassicTheme() const = 0;
    virtual void SetClassicTheme(int index) = 0;
    /// @brief The font's pixel size; a new one is saved at once (it is loaded when the launcher starts).
    virtual bool IsInfoPanelEnabled() const = 0;
    virtual void SetInfoPanelEnabled(bool enabled) = 0;
    virtual int GetFontSize() const = 0;
    virtual void SetFontSize(int px) = 0;
    virtual bool IsShowUnknownFilesEnabled() const = 0;
    virtual void SetShowUnknownFilesEnabled(bool enabled) = 0;
    /// @brief Whether the console has a GBA slot (DS and DS Lite).
    virtual bool IsGbaSupported() const = 0;
    /// @brief The title of the cart in the GBA slot as found when the settings sheet
    ///        opened, or nullptr when there is none.
    virtual const char* GetGbaCartTitle() const = 0;
    /// @brief Asks the app to boot the GBA cart; it does so on its next update.
    virtual void RequestGbaBoot() = 0;
    /// @brief True once after RequestGbaBoot.
    virtual bool TakeGbaBootRequest() = 0;
    /// @brief Which screen shows the GBA picture, saved at once.
    virtual bool IsGbaBottomScreen() const = 0;
    virtual void SetGbaBottomScreen(bool bottom) = 0;
    /// @brief Minutes without input before the screens go dark (0 = never), saved at once.
    virtual int GetScreenSaverMinutes() const = 0;
    virtual void SetScreenSaverMinutes(int minutes) = 0;
    /// @brief The animated start-up page and its chime, saved at once.
    virtual bool IsBootIntroEnabled() const = 0;
    virtual void SetBootIntroEnabled(bool enabled) = 0;
    /// @brief Hides the highlighted game from the list, or shows it again. Rebuilds the
    ///        list and closes the menu.
    virtual bool IsSelectedHidden() const = 0;
    virtual void ToggleHiddenOfSelected() = 0;
    /// @brief Leaves for the GBA slot page.
    virtual void GotoGbaSlot() = 0;
    /// @brief The GBA slot jobs of the settings: 0 start the Supercard's own menu, 1 check the
    ///        firmware, 2 back up the flash, 3 update, 4 rescue, 5 USB drive.
    virtual void GotoGbaTool(int tool) = 0;
    /// @brief The GBA mode options: the DS Lite brightness 0..3, and the switches
    ///        0 border, 1 the info on it, 2 the save backup.
    virtual int GetGbaBacklight() const = 0;
    virtual void SetGbaBacklight(int level) = 0;
    virtual bool GetGbaFlag(int which) const = 0;
    virtual void SetGbaFlag(int which, bool on) = 0;

    /// @brief The page of the main screen shown now, and the page switches L and R make.
    virtual BrowserPage GetPage() const = 0;
    virtual void SetPage(BrowserPage page) = 0;
    virtual void NextPage() = 0;
    virtual void PreviousPage() = 0;
    /// @brief The GBA pages exist only on a console with a GBA slot.
    virtual bool IsPageAvailable(BrowserPage page) const = 0;

    /// @brief SELECT's file menu and what it does. The marks belong to the folder shown;
    ///        with none marked the highlighted item is what an action is about.
    virtual void ShowFileMenu() = 0;
    virtual void HideFileMenu() = 0;
    /// @brief Whether the page is a folder of a card (the others are lists).
    virtual bool CanUseFileMenu() const = 0;
    virtual bool IsMultiSelect() const = 0;
    virtual void SetMultiSelect(bool multiSelect) = 0;
    virtual void ToggleMark(const char* name) = 0;
    virtual bool IsMarked(const char* name) const = 0;
    /// @brief The folder shown, with its drive ("fat:/Games"), or the page's name for the lists.
    virtual const TCHAR* GetCurrentPath() const = 0;
    virtual void MarkAll() = 0;
    virtual void ClearMarks() = 0;
    virtual u32 GetMarkedCount() const = 0;
    /// @brief The items an action would be about now: the marked ones, else the highlighted one.
    virtual u32 GetTargetCount() const = 0;
    virtual bool IsTargetAGame() const = 0;
    virtual void CopyToClipboard(bool cut) = 0;
    virtual u32 GetClipboardCount() const = 0;
    /// @brief Does the action as a job: the windows of the main screen ask and show how it goes.
    virtual void RunFileAction(FileAction action) = 0;
    /// @brief The job that has the windows now (a file action or a tool for the GBA cart), or null.
    virtual FileJob* GetFileJob() = 0;

    virtual void Update() = 0;

    /// @brief Records that the last list move was a big jump by L/R, so the
    ///        letter chip shows for those and not for a d-pad step.
    virtual void NotifyBigStepJump() = 0;
    /// @brief Returns whether a big jump has happened since the last call, and
    ///        clears the flag.
    virtual bool ConsumeBigStepJump() = 0;

    virtual const SdFolder& GetSdFolder() const = 0;

    virtual const RomBrowserStateMachine& GetStateMachine() const = 0;

    virtual const SharedPtr<RomBrowserViewModel>& GetRomBrowserViewModel() = 0;

    virtual TaskQueueBase* GetIoTaskQueue() const = 0;
    virtual TaskQueueBase* GetBgTaskQueue() const = 0;
    virtual const ICoverRepository& GetCoverRepository() const = 0;
    virtual const IIconRepository& GetIconRepository() const = 0;
    virtual const IBannerRepository& GetBannerRepository() const = 0;
    virtual const ICheatRepository& GetCheatRepository() const = 0;
    virtual IGameDataService* GetGameDataService() = 0;

    virtual const RomBrowserDisplaySettings& GetRomBrowserDisplaySettings() const = 0;

    /// @brief Returns where the launcher keeps the save file of a DS game.
    virtual SaveLocation GetSaveLocation() const = 0;

    virtual void SetRomBrowserDisplaySettings(
        const RomBrowserDisplaySettings& romBrowserDisplaySettings) = 0;

    /// @brief DS Lite backlight level (0..3), or -1 when the user never
    ///        picked one (the firmware's level is left untouched then).
    virtual int GetBacklightLevel() const = 0;
    virtual void SetBacklightLevel(int level) = 0;
    /// @brief Whether this console has backlight levels to set (the DS Lite
    ///        does; the original DS, the DSi and the 3DS do not).
    virtual bool HasBacklightLevels() const = 0;

    virtual const FileInfo& GetTriggerFileInfo() const = 0;
};

inline IRomBrowserController::~IRomBrowserController() { }
