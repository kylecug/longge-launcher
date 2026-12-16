#pragma once
#include "../IRomBrowserController.h"
#include "gui/FrameRate.h"

/// @brief View model for the settings sheet START opens: the launcher-wide settings, and
///        the way on to the theme screen and the display sheet.
class GlobalSettingsViewModel
{
public:
    explicit GlobalSettingsViewModel(IRomBrowserController* romBrowserController)
        : _romBrowserController(romBrowserController) { }

    void GotoThemes() { _romBrowserController->GotoSettingsScreen(); }
    void ShowDisplaySettings() { _romBrowserController->ShowDisplaySettings(); }

    int GetRefreshLevel() const { return _romBrowserController->GetRefreshLevel(); }
    void CycleRefreshLevel() { _romBrowserController->SetRefreshLevel((GetRefreshLevel() + 1) % FrameRate::kLevelCount); }

    bool IsAutoStartEnabled() const { return _romBrowserController->IsAutoStartEnabled(); }
    void ToggleAutoStart() { _romBrowserController->SetAutoStartEnabled(!IsAutoStartEnabled()); }

    bool IsKeySoundsEnabled() const { return _romBrowserController->IsKeySoundsEnabled(); }
    void ToggleKeySounds() { _romBrowserController->SetKeySoundsEnabled(!IsKeySoundsEnabled()); }

    bool IsShowHiddenGamesEnabled() const { return _romBrowserController->IsShowHiddenGamesEnabled(); }
    void ToggleShowHiddenGames() { _romBrowserController->SetShowHiddenGamesEnabled(!IsShowHiddenGamesEnabled()); }
    bool IsShowUnknownFilesEnabled() const { return _romBrowserController->IsShowUnknownFilesEnabled(); }
    void ToggleShowUnknownFiles() { _romBrowserController->SetShowUnknownFilesEnabled(!IsShowUnknownFilesEnabled()); }

    bool IsGbaSupported() const { return _romBrowserController->IsGbaSupported(); }
    const char* GetGbaCartTitle() const { return _romBrowserController->GetGbaCartTitle(); }
    void BootGbaCart() { _romBrowserController->RequestGbaBoot(); }
    void GotoGbaSlot() { _romBrowserController->GotoGbaSlot(); }
    bool IsGbaBottomScreen() const { return _romBrowserController->IsGbaBottomScreen(); }
    void ToggleGbaScreen() { _romBrowserController->SetGbaBottomScreen(!IsGbaBottomScreen()); }

    int GetScreenSaverMinutes() const { return _romBrowserController->GetScreenSaverMinutes(); }
    void CycleScreenSaver()
    {
        // off, then 1, 3 and 5 minutes
        int minutes = GetScreenSaverMinutes();
        _romBrowserController->SetScreenSaverMinutes(minutes == 0 ? 1 : minutes == 1 ? 3 : minutes == 3 ? 5 : 0);
    }

    bool IsBootIntroEnabled() const { return _romBrowserController->IsBootIntroEnabled(); }
    void ToggleBootIntro() { _romBrowserController->SetBootIntroEnabled(!IsBootIntroEnabled()); }

    void Close() { _romBrowserController->HideGlobalSettings(); }

private:
    IRomBrowserController* _romBrowserController;
};
