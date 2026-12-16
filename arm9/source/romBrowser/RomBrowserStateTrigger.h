#pragma once

enum class RomBrowserStateTrigger
{
    None,
    Navigate,
    ChangeDisplayMode,
    ShowGameInfo,
    HideGameInfo,
    FolderLoadDone,
    Launch,
    LaunchRefused,
    ShowDisplaySettings,
    HideDisplaySettings,
    GotoSettingsScreen,
    GotoGbaSlot,
    ShowRecents,
    HideRecents,
    ShowFavorites,
    HideFavorites,
    ShowStatistics,
    HideStatistics,
    ShowDeleteConfirm,
    HideDeleteConfirm,
    ShowMenu,
    HideMenu,
    ShowAbout,
    HideAbout,
    ShowSavePicker,
    HideSavePicker,
    ShowGlobalSettings,
    HideGlobalSettings
};
