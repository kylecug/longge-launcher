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