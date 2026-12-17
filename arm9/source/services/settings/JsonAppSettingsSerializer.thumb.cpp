#include "common.h"
#include <memory>
#include "json/ArduinoJson.h"
#include "AppSettings.h"
#include "fat/File.h"
#include "gui/input/InputKey.h"
#include "JsonAppSettingsSerializer.h"

#pragma GCC optimize("Os")

#define JSON_RESERVED_SIZE  3072

#define KEY_LANGUAGE                 "language"
#define KEY_ROM_BROWSER_LAYOUT       "romBrowserLayout"
#define KEY_ROM_BROWSER_SORT_MODE    "romBrowserSortMode"
#define KEY_ROM_BROWSER_HIDE_EMPTY_FOLDERS  "romBrowserHideEmptyFolders"
#define KEY_ROM_BROWSER_LIST_2D      "romBrowserList2D"
#define KEY_THEME                    "theme"
#define KEY_LAST_USED_FILE_PATH      "lastUsedFilePath"
#define KEY_BACKLIGHT_LEVEL          "backlightLevel"
#define KEY_REFRESH_75HZ             "refresh75Hz"
#define KEY_REFRESH_LEVEL            "refreshLevel"
#define KEY_AUTO_START               "autoStart"
#define KEY_KEY_SOUNDS               "keySounds"
#define KEY_ANIM_SPEED               "animSpeed"
#define KEY_UI_ANIM                  "uiAnim"
#define KEY_SHOW_HIDDEN_GAMES        "showHiddenGames"
#define KEY_SHOW_UNKNOWN_FILES       "showUnknownFiles"
#define KEY_CLASSIC_THEME            "classicTheme"
#define KEY_FONT_SIZE                "fontSize"
#define KEY_INFO_PANEL               "infoPanel"
#define KEY_GBA_BOTTOM_SCREEN        "gbaBottomScreen"
#define KEY_SCREEN_SAVER_MINUTES     "screenSaverMinutes"
#define KEY_BOOT_INTRO               "bootIntro"
#define KEY_SAVE_LOCATION            "saveLocation"
#define KEY_LAUNCH_TRACKING          "launchTracking"
#define KEY_EXIT_COMBO               "exitCombo"
#define KEY_GBA_SLOT                 "gbaSlot"
// "screen" before Longge DS 0.5 saved the old default (top) on every launch;
// a new key lets the new default (bottom) apply to those installs too
#define KEY_GBA_SCREEN               "gbaScreen"
#define KEY_GBA_BACKLIGHT            "backlight"
#define KEY_GBA_BORDER               "border"
#define KEY_GBA_BORDER_INFO          "borderInfo"
#define KEY_GBA_SAVE_BACKUP          "saveBackup"
#define KEY_GBA_SOUNDS               "sounds"
#define KEY_GBA_GAME                 "game"
#define KEY_FILE_ASSOCIATIONS        "fileAssociations"
#define KEY_FILE_ASSOCIATIONS_APPLICATION_PATH  "appPath"

static const struct { const char* name; InputKey key; } sExitComboKeyNames[] =
{
    { "A", InputKey::A }, { "B", InputKey::B }, { "X", InputKey::X }, { "Y", InputKey::Y },
    { "L", InputKey::L }, { "R", InputKey::R }, { "Start", InputKey::Start },
    { "Select", InputKey::Select }, { "Up", InputKey::DpadUp }, { "Down", InputKey::DpadDown },
    { "Left", InputKey::DpadLeft }, { "Right", InputKey::DpadRight }
};

/// @brief Keys of an exit combo like "L+R+Start+Down": names joined by +, in any order
///        and case, with spaces allowed. A name it doesn't know gives 0. A, B, X and Y
///        are known too, for a loader that takes them one day; today's turns them down.
static u16 parseExitCombo(const char* text)
{
    InputKey keys = InputKey::None;
    while (true)
    {
        while (*text == ' ')
            text++;
        u32 length = 0;
        while (text[length] != 0 && text[length] != '+' && text[length] != ' ')
            length++;
        bool known = false;
        for (const auto& keyName : sExitComboKeyNames)
        {
            if (strlen(keyName.name) == length && strncasecmp(text, keyName.name, length) == 0)
            {
                keys |= keyName.key;
                known = true;
                break;
            }
        }
        // also an empty name, as in "" or "L+R+"
        if (!known)
            return 0;
        text += length;
        while (*text == ' ')
            text++;
        if (*text == 0)
            return (u16)keys;
        if (*text != '+')
            return 0;
        text++;
    }
}

/// @brief The names of the keys joined by +, like "L+R+Start+Down", or "" for none.
///        All twelve take 43 characters.
static void formatExitCombo(u16 keys, String<char, AppSettings::EXIT_COMBO_MAX_LENGTH>& text)
{
    char buffer[AppSettings::EXIT_COMBO_MAX_LENGTH + 1];
    u32 length = 0;
    for (const auto& keyName : sExitComboKeyNames)
    {
        if ((keys & (u16)keyName.key) == 0)
            continue;
        if (length != 0)
            buffer[length++] = '+';
        strcpy(buffer + length, keyName.name);
        length += strlen(keyName.name);
    }
    buffer[length] = 0;
    text = buffer;
}

static const char* serializeRomBrowserLayout(RomBrowserLayout romBrowserLayout)
{
    switch (romBrowserLayout)
    {
        case RomBrowserLayout::HorizontalIconGrid:
            return "HorizontalIconGrid";
        case RomBrowserLayout::VerticalIconGrid:
            return "VerticalIconGrid";
        case RomBrowserLayout::BannerList:
            return "BannerList";
        case RomBrowserLayout::FileList:
            return "FileList";
        case RomBrowserLayout::CoverFlow:
            return "CoverFlow";
        case RomBrowserLayout::SmallIconList:
            return "SmallIconList";
        default:
            return "";
    }
}

static bool tryParseRomBrowserLayout(
    const char* romBrowserLayoutString, RomBrowserLayout& romBrowserLayout)
{
    if (!romBrowserLayoutString)
        return false;

    if (!strcasecmp(romBrowserLayoutString, "HorizontalIconGrid"))
        romBrowserLayout = RomBrowserLayout::HorizontalIconGrid;
    else if (!strcasecmp(romBrowserLayoutString, "VerticalIconGrid"))
        romBrowserLayout = RomBrowserLayout::VerticalIconGrid;
    else if (!strcasecmp(romBrowserLayoutString, "BannerList"))
        romBrowserLayout = RomBrowserLayout::BannerList;
    else if (!strcasecmp(romBrowserLayoutString, "FileList"))
        romBrowserLayout = RomBrowserLayout::FileList;
    else if (!strcasecmp(romBrowserLayoutString, "CoverFlow"))
        romBrowserLayout = RomBrowserLayout::CoverFlow;
    else if (!strcasecmp(romBrowserLayoutString, "SmallIconList"))
        romBrowserLayout = RomBrowserLayout::SmallIconList;
    else
        return false;

    return true;
}

static const char* serializeRomBrowserSortMode(RomBrowserSortMode romBrowserSortMode)
{
    switch (romBrowserSortMode)
    {
        case RomBrowserSortMode::NameAscending:
            return "NameAscending";
        case RomBrowserSortMode::NameDescending:
            return "NameDescending";
        case RomBrowserSortMode::LastModified:
            return "LastModified";
        default:
            return "";
    }
}

static bool tryParseRomBrowserSortMode(
    const char* romBrowserDisplayModeString, RomBrowserSortMode& romBrowserSortMode)
{
    if (!romBrowserDisplayModeString)
        return false;

    if (!strcasecmp(romBrowserDisplayModeString, "NameAscending"))
        romBrowserSortMode = RomBrowserSortMode::NameAscending;
    else if (!strcasecmp(romBrowserDisplayModeString, "NameDescending"))
        romBrowserSortMode = RomBrowserSortMode::NameDescending;
    else if (!strcasecmp(romBrowserDisplayModeString, "LastModified"))
        romBrowserSortMode = RomBrowserSortMode::LastModified;
    else
        return false;

    return true;
}

static const char* serializeSaveLocation(SaveLocation saveLocation)
{
    switch (saveLocation)
    {
        case SaveLocation::NextToRom:
            return "rom";
        case SaveLocation::SavesFolder:
            return "saves";
        default:
            return "";
    }
}

static bool tryParseSaveLocation(const char* saveLocationString, SaveLocation& saveLocation)
{
    if (!saveLocationString)
        return false;

    if (!strcasecmp(saveLocationString, "rom"))
        saveLocation = SaveLocation::NextToRom;
    else if (!strcasecmp(saveLocationString, "saves"))
        saveLocation = SaveLocation::SavesFolder;
    else
        return false;

    return true;
}

static bool tryParseFileAssociations(const JsonObjectConst& json, AppSettings* appSettings)
{
    if (json.isNull())
    {
        return false;
    }

    appSettings->fileAssociations = std::make_unique_for_overwrite<FileAssociation[]>(json.size());
    int i = 0;
    for (auto item : json)
    {
        auto extension = item.key().c_str();
        auto appPath = item.value()[KEY_FILE_ASSOCIATIONS_APPLICATION_PATH].as<const char*>();
        appSettings->fileAssociations[i++] = FileAssociation(extension, appPath);
    }
    appSettings->numberOfFileAssociations = i;
    return true;
}

static void serializeFileAssociations(DynamicJsonDocument& json, const AppSettings* appSettings)
{
    auto jsonObject = json[KEY_FILE_ASSOCIATIONS].to<JsonObject>();
    for (u32 i = 0; i < appSettings->numberOfFileAssociations; i++)
    {
        const auto& fileAssociation = appSettings->fileAssociations[i];
        auto jsonAssociation = jsonObject[fileAssociation.extension.GetString()].to<JsonObject>();
        jsonAssociation[KEY_FILE_ASSOCIATIONS_APPLICATION_PATH] = fileAssociation.applicationPath.GetString();
    }
}

static std::unique_ptr<u8[]> writeJson(const AppSettings* appSettings, u32& length)
{
    DynamicJsonDocument json(JSON_RESERVED_SIZE);
    json[KEY_LANGUAGE] = appSettings->language.GetString();
    json[KEY_ROM_BROWSER_LAYOUT] = serializeRomBrowserLayout(appSettings->romBrowserDisplaySettings.layout);
    json[KEY_ROM_BROWSER_SORT_MODE] = serializeRomBrowserSortMode(appSettings->romBrowserDisplaySettings.sortMode);
    json[KEY_ROM_BROWSER_HIDE_EMPTY_FOLDERS] = appSettings->romBrowserDisplaySettings.hideEmptyFolders;
    json[KEY_ROM_BROWSER_LIST_2D] = appSettings->romBrowserDisplaySettings.list2D;
    json[KEY_THEME] = appSettings->theme.GetString();
    json[KEY_LAST_USED_FILE_PATH] = appSettings->lastUsedFilePath.GetString();
    // only written once the user picked a level; -1 keeps the firmware's
    if (appSettings->backlightLevel >= 0)
        json[KEY_BACKLIGHT_LEVEL] = appSettings->backlightLevel;
    if (appSettings->refreshLevel > 0)
        json[KEY_REFRESH_LEVEL] = appSettings->refreshLevel;
    json[KEY_AUTO_START] = appSettings->autoStart;
    json[KEY_KEY_SOUNDS] = appSettings->keySounds;
    json[KEY_ANIM_SPEED] = appSettings->animSpeed;
    json[KEY_UI_ANIM] = appSettings->uiAnim;
    json[KEY_SHOW_HIDDEN_GAMES] = appSettings->showHiddenGames;
    json[KEY_SHOW_UNKNOWN_FILES] = appSettings->showUnknownFiles;
    json[KEY_CLASSIC_THEME] = appSettings->classicTheme;
    json[KEY_FONT_SIZE] = appSettings->fontSize;
    json[KEY_INFO_PANEL] = appSettings->infoPanel;
    json[KEY_GBA_BOTTOM_SCREEN] = appSettings->gbaBottomScreen;
    json[KEY_SCREEN_SAVER_MINUTES] = appSettings->screenSaverMinutes;
    json[KEY_BOOT_INTRO] = appSettings->bootIntro;
    json[KEY_SAVE_LOCATION] = serializeSaveLocation(appSettings->saveLocation);
    json[KEY_LAUNCH_TRACKING] = appSettings->launchTracking;
    // written back as it was read, a typo included, and left out when there was none
    if (appSettings->exitCombo.GetString()[0] != 0)
        json[KEY_EXIT_COMBO] = appSettings->exitCombo.GetString();
    {
        auto gbaSlot = json[KEY_GBA_SLOT].to<JsonObject>();
        gbaSlot[KEY_GBA_SCREEN] = appSettings->gbaScreen;
        gbaSlot[KEY_GBA_BACKLIGHT] = appSettings->gbaBacklight;
        gbaSlot[KEY_GBA_BORDER] = appSettings->gbaBorder;
        gbaSlot[KEY_GBA_BORDER_INFO] = appSettings->gbaBorderInfo;
        gbaSlot[KEY_GBA_GAME] = appSettings->gbaGame.GetString();
        gbaSlot[KEY_GBA_SAVE_BACKUP] = appSettings->gbaSaveBackup;
        gbaSlot[KEY_GBA_SOUNDS] = appSettings->gbaSounds;
    }
    serializeFileAssociations(json, appSettings);

    u32 outputSize = measureJsonPretty(json);
    std::unique_ptr<u8[]> fileData(new(cache_align) u8[outputSize]);

    serializeJsonPretty(json, fileData.get(), outputSize);

    length = outputSize;
    return fileData;
}

void JsonAppSettingsSerializer::Serialize(const AppSettings* appSettings, const char* filePath) const
{
    u32 length = 0;
    std::unique_ptr<u8[]> fileData = writeJson(appSettings, length);

    const auto file = std::make_unique<File>();
    if (file->Open(filePath, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK)
    {
        LOG_ERROR("Couldn't open settings file for writing\n");
        return;
    }

    u32 bytesWritten;
    if (file->Write(fileData.get(), length, bytesWritten) != FR_OK || bytesWritten != length)
    {
        LOG_ERROR("Error while writing settings file\n");
        return;
    }

    LOG_DEBUG("Settings file written\n");
}

static void readJson(AppSettings* appSettings, const JsonDocument& json)
{
    appSettings->language = json[KEY_LANGUAGE] | appSettings->language.GetString();
    appSettings->theme = json[KEY_THEME] | appSettings->theme.GetString();
    appSettings->lastUsedFilePath = json[KEY_LAST_USED_FILE_PATH] | appSettings->lastUsedFilePath.GetString();

    // the old on/off switch was the fastest level
    appSettings->refreshLevel = json[KEY_REFRESH_LEVEL] | ((json[KEY_REFRESH_75HZ] | false) ? 4 : 0);
    if (appSettings->refreshLevel < 0 || appSettings->refreshLevel > 4)
        appSettings->refreshLevel = 0;
    appSettings->autoStart = json[KEY_AUTO_START] | false;
    appSettings->keySounds = json[KEY_KEY_SOUNDS] | true;
    {
        int speed = json[KEY_ANIM_SPEED] | 2;
        appSettings->animSpeed = (u8)(speed < 0 ? 0 : speed > 4 ? 4 : speed);
    }
    appSettings->uiAnim = json[KEY_UI_ANIM] | true;
    appSettings->showHiddenGames = json[KEY_SHOW_HIDDEN_GAMES] | false;
    appSettings->showUnknownFiles = json[KEY_SHOW_UNKNOWN_FILES] | false;
    appSettings->classicTheme = json[KEY_CLASSIC_THEME] | 1;
    appSettings->fontSize = json[KEY_FONT_SIZE] | 12;
    appSettings->infoPanel = json[KEY_INFO_PANEL] | true;
    appSettings->gbaBottomScreen = json[KEY_GBA_BOTTOM_SCREEN] | true;
    int screenSaver = json[KEY_SCREEN_SAVER_MINUTES] | 0;
    appSettings->screenSaverMinutes = screenSaver == 1 || screenSaver == 3 || screenSaver == 5 ? screenSaver : 0;
    appSettings->bootIntro = json[KEY_BOOT_INTRO] | true;
    int backlightLevel = json[KEY_BACKLIGHT_LEVEL] | -1;
    if (backlightLevel >= 0 && backlightLevel <= 3)
        appSettings->backlightLevel = (s8)backlightLevel;

    RomBrowserLayout romBrowserLayout;
    if (tryParseRomBrowserLayout(json[KEY_ROM_BROWSER_LAYOUT].as<const char*>(),
            romBrowserLayout))
    {
        appSettings->romBrowserDisplaySettings.layout = romBrowserLayout;
    }
    RomBrowserSortMode romBrowserSortMode;
    if (tryParseRomBrowserSortMode(json[KEY_ROM_BROWSER_SORT_MODE].as<const char*>(),
            romBrowserSortMode))
    {
        appSettings->romBrowserDisplaySettings.sortMode = romBrowserSortMode;
    }
    appSettings->romBrowserDisplaySettings.hideEmptyFolders =
        json[KEY_ROM_BROWSER_HIDE_EMPTY_FOLDERS] | appSettings->romBrowserDisplaySettings.hideEmptyFolders;
    appSettings->romBrowserDisplaySettings.list2D =
        json[KEY_ROM_BROWSER_LIST_2D] | appSettings->romBrowserDisplaySettings.list2D;

    SaveLocation saveLocation;
    if (tryParseSaveLocation(json[KEY_SAVE_LOCATION].as<const char*>(), saveLocation))
    {
        appSettings->saveLocation = saveLocation;
    }
    appSettings->launchTracking = json[KEY_LAUNCH_TRACKING] | appSettings->launchTracking;
    // read whole, as PicoDex reads it; a text too long to keep goes back as the keys
    // it names, so cutting it can't change them, and is left out when it names none
    const char* exitCombo = json[KEY_EXIT_COMBO] | "";
    appSettings->exitComboKeys = parseExitCombo(exitCombo);
    if (strlen(exitCombo) <= AppSettings::EXIT_COMBO_MAX_LENGTH)
        appSettings->exitCombo = exitCombo;
    else
        formatExitCombo(appSettings->exitComboKeys, appSettings->exitCombo);

    {
        int gbaScreen = json[KEY_GBA_SLOT][KEY_GBA_SCREEN] | -1;
        appSettings->gbaScreen = (gbaScreen == 0 || gbaScreen == 1) ? (s8)gbaScreen : -1;
        int gbaBacklight = json[KEY_GBA_SLOT][KEY_GBA_BACKLIGHT] | -1;
        appSettings->gbaBacklight = (gbaBacklight >= 0 && gbaBacklight <= 3) ? (s8)gbaBacklight : -1;
        appSettings->gbaBorder = json[KEY_GBA_SLOT][KEY_GBA_BORDER] | appSettings->gbaBorder;
        appSettings->gbaBorderInfo = json[KEY_GBA_SLOT][KEY_GBA_BORDER_INFO] | appSettings->gbaBorderInfo;
        appSettings->gbaGame = json[KEY_GBA_SLOT][KEY_GBA_GAME] | appSettings->gbaGame.GetString();
        appSettings->gbaSaveBackup = json[KEY_GBA_SLOT][KEY_GBA_SAVE_BACKUP] | appSettings->gbaSaveBackup;
        appSettings->gbaSounds = json[KEY_GBA_SLOT][KEY_GBA_SOUNDS] | appSettings->gbaSounds;
    }

    tryParseFileAssociations(json[KEY_FILE_ASSOCIATIONS], appSettings);
}

bool JsonAppSettingsSerializer::Deserialize(AppSettings* appSettings, const char* filePath) const
{
    const auto file = std::make_unique<File>();
    if (file->Open(filePath, FA_READ | FA_OPEN_EXISTING) != FR_OK)
        return false;

    u32 fileSize = file->GetSize();
    if (fileSize == 0)
        return false;

    std::unique_ptr<u8[]> fileData(new(cache_align) u8[fileSize]);
    u8* fileDataPtr = fileData.get();

    u32 bytesRead = 0;
    if (file->Read(fileDataPtr, fileSize, bytesRead) != FR_OK)
        return false;

    DynamicJsonDocument json(JSON_RESERVED_SIZE);
    if (deserializeJson(json, fileDataPtr, fileSize) != DeserializationError::Ok)
        return false;

    readJson(appSettings, json);

    return true;
}
