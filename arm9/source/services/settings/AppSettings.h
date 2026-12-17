#pragma once
#include <memory>
#include "core/String.h"
#include "RomBrowserDisplaySettings.h"
#include "SaveLocation.h"
#include "FileAssociation.h"

class AppSettings
{
public:
    String<char, 16> language = "english";
    String<char, 64> theme = "material";
    String<char, 256> lastUsedFilePath = "";
    /// @brief DS Lite backlight level (0 = low .. 3 = max), or -1 to leave
    ///        the firmware's level untouched (the default until the user
    ///        picks one in display settings).
    s8 backlightLevel = -1;
    SaveLocation saveLocation = SaveLocation::NextToRom;
    /// @brief Whether a launch is recorded in the game data (launch count,
    ///        play time, last played). Off, nothing about launches is
    ///        written; favorites and completed marks keep working.
    bool launchTracking = true;
    /// @brief The experimental 75 Hz refresh rate (see FrameRate). Holding SELECT
    ///        while the launcher starts leaves it off for that run.
    /// 0 = 60 Hz; 1 to 4 the faster screen rates of FrameRate (an experiment)
    int refreshLevel = 0;
    /// @brief Starts the game launched last as soon as the launcher is up, unless B is
    ///        held while it starts (see RomBrowserController's Start state).
    bool autoStart = false;
    /// @brief Short clicks on moving and choosing (see KeySounds).
    bool keySounds = true;
    /// @brief SuperFW's animation speed (0 to 4: 8, 12, 24, 32, 48 pixels a second on a running name) and whether the
    ///        pages and windows animate at all.
    u8 animSpeed = 2;
    bool uiAnim = true;
    /// @brief Whether games hidden from the Y menu still show in the list.
    bool showHiddenGames = false;
    bool showUnknownFiles = false;
    /// @brief The colours of the classic screen: one of the firmware's 20 themes (1: Midnight).
    int classicTheme = 1;
    /// @brief The pixel size of the font, /_pico/fonts/<size>px.nft2.
    int fontSize = 12;
    /// @brief The panel right of the list on the classic screen (icon, title, code, play time).
    bool infoPanel = true;
    /// @brief Which screen shows a GBA cart's picture (DS and DS Lite only).
    bool gbaBottomScreen = true;
    /// @brief Minutes without input before both screens go dark (0 = never).
    u8 screenSaverMinutes = 0;
    /// @brief The animated start-up page and its chime.
    bool bootIntro = true;
    static constexpr u32 EXIT_COMBO_MAX_LENGTH = 64;
    /// @brief The in-game exit combo as settings.json has it, kept to write it back
    ///        unchanged when it fits, and its keys for Pico Loader Enhanced: 0 when it
    ///        is empty or names an unknown key, and the loader turns 0 into its default.
    String<char, EXIT_COMBO_MAX_LENGTH> exitCombo = "";
    u16 exitComboKeys = 0;
    RomBrowserDisplaySettings romBrowserDisplaySettings;

    /// @brief GBA slot page: the screen the GBA picture goes to (0 top,
    ///        1 bottom), or -1 for the console's own GBA screen setting.
    s8 gbaScreen = -1;
    /// @brief GBA slot page: DS Lite backlight level 0..3 for GBA mode, or -1
    ///        for the launcher's own level.
    s8 gbaBacklight = -1;
    /// @brief GBA slot page: draw a border around the GBA picture.
    bool gbaBorder = true;
    /// @brief GBA slot page: write the date, name and battery on the border.
    bool gbaBorderInfo = true;
    /// @brief GBA slot page: the game picked on the Supercard's own SD card
    ///        ("gba:/..."), or empty for the firmware's menu.
    String<char, 256> gbaGame = "";
    /// @brief GBA slot: copy the game's save to the DS card before it starts.
    bool gbaSaveBackup = true;
    /// @brief GBA slot page: the sounds of the keys and the pen.
    bool gbaSounds = true;

    std::unique_ptr<FileAssociation[]> fileAssociations;
    u32 numberOfFileAssociations = 0;
};