#pragma once
#include "../IRomBrowserController.h"

/// @brief View model for the settings sheet START opens: the launcher-wide settings, and
///        the way on to the theme screen and the display sheet.
class GlobalSettingsViewModel
{
public:
    explicit GlobalSettingsViewModel(IRomBrowserController* romBrowserController)
        : _romBrowserController(romBrowserController) { }

    void GotoThemes() { _romBrowserController->GotoSettingsScreen(); }
    void ShowDisplaySettings() { _romBrowserController->ShowDisplaySettings(); }

    bool IsRefresh75HzEnabled() const { return _romBrowserController->IsRefresh75HzEnabled(); }
    void ToggleRefresh75Hz() { _romBrowserController->SetRefresh75HzEnabled(!IsRefresh75HzEnabled()); }

    bool IsAutoStartEnabled() const { return _romBrowserController->IsAutoStartEnabled(); }
    void ToggleAutoStart() { _romBrowserController->SetAutoStartEnabled(!IsAutoStartEnabled()); }

    bool IsKeySoundsEnabled() const { return _romBrowserController->IsKeySoundsEnabled(); }
    void ToggleKeySounds() { _romBrowserController->SetKeySoundsEnabled(!IsKeySoundsEnabled()); }

    bool IsShowHiddenGamesEnabled() const { return _romBrowserController->IsShowHiddenGamesEnabled(); }
    void ToggleShowHiddenGames() { _romBrowserController->SetShowHiddenGamesEnabled(!IsShowHiddenGamesEnabled()); }

    void Close() { _romBrowserController->HideGlobalSettings(); }

private:
    IRomBrowserController* _romBrowserController;
};
