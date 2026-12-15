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
    bool refresh75Hz = false;
    /// @brief Starts the game launched last as soon as the launcher is up, unless B is
    ///        held while it starts (see RomBrowserController's Start state).
    bool autoStart = false;
    /// @brief Short clicks on moving and choosing (see KeySounds).
    bool keySounds = true;
    /// @brief Whether games hidden from the Y menu still show in the list.
    bool showHiddenGames = false;
    RomBrowserDisplaySettings romBrowserDisplaySettings;

    std::unique_ptr<FileAssociation[]> fileAssociations;
    u32 numberOfFileAssociations = 0;
};