#include "common.h"
#include <nds/system.h>
#include "common.h"
#include <nds/system.h>
#include <memory>
#include "fat/File.h"
#include "json/ArduinoJson.h"
#include "core/mini-printf.h"
#include "core/math/Rgb.h"
#include "ThemeInfoFactory.h"

#pragma GCC optimize("Os")

#define JSON_RESERVED_SIZE  3072

#define KEY_TYPE            "type"
#define KEY_NAME            "name"
#define KEY_DESCRIPTION     "description"
#define KEY_AUTHOR          "author"
#define KEY_PRIMARY_COLOR   "primaryColor"
#define KEY_COLOR_R         "r"
#define KEY_COLOR_G         "g"
#define KEY_COLOR_B         "b"
#define KEY_DARK_THEME      "darkTheme"
#define KEY_STYLE           "style"

static bool tryParseThemeType(const char* themeTypeString, ThemeType& themeType)
{
    if (!themeTypeString)
        return false;

    if (!strcasecmp(themeTypeString, "Material"))
        themeType = ThemeType::Material;
    else if (!strcasecmp(themeTypeString, "Custom"))
        themeType = ThemeType::Custom;
    else if (!strcasecmp(themeTypeString, "Modern"))
        themeType = ThemeType::Modern;
    else
        return false;

    return true;
}

static Rgb<8, 8, 8> parseColor(const JsonObjectConst& json, const Rgb<8, 8, 8>& defaultColor)
{
    if (json.isNull())
    {
        return defaultColor;
    }

    return Rgb<8, 8, 8>(
        json[KEY_COLOR_R] | 0,
        json[KEY_COLOR_G] | 0,
        json[KEY_COLOR_B] | 0
    );
}


/// @brief A color as {"r","g","b"} or as a "#rrggbb" string.
static bool tryParseAnyColor(const JsonVariantConst& json, Rgb<8, 8, 8>& color)
{
    if (json.isNull())
        return false;
    if (json.is<const char*>())
    {
        const char* text = json.as<const char*>();
        if (!text)
            return false;
        if (*text == '#')
            text++;
        u32 value = 0;
        int digits = 0;
        for (; *text && digits < 6; text++, digits++)
        {
            char c = *text;
            u32 d;
            if (c >= '0' && c <= '9') d = c - '0';
            else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
            else return false;
            value = (value << 4) | d;
        }
        if (digits != 6)
            return false;
        color = Rgb<8, 8, 8>((value >> 16) & 0xFF, (value >> 8) & 0xFF, value & 0xFF);
        return true;
    }
    color = Rgb<8, 8, 8>(json[KEY_COLOR_R] | 0, json[KEY_COLOR_G] | 0, json[KEY_COLOR_B] | 0);
    return true;
}

static int lookupName(const char* text, const char* const* names, int count, int fallback)
{
    if (!text)
        return fallback;
    for (int i = 0; i < count; i++)
        if (!strcasecmp(text, names[i]))
            return i;
    return fallback;
}

// The DS favourite colours, as the DS menu shows them (the Longge theme's accent)
static Rgb<8, 8, 8> userAccentColor()
{
    static const u8 kFavoriteColors[16][3] =
    {
        { 0x61, 0x82, 0x9A }, { 0xBA, 0x49, 0x00 }, { 0xFB, 0x00, 0x18 }, { 0xFB, 0x8A, 0xFB },
        { 0xFB, 0x92, 0x00 }, { 0xF3, 0xE3, 0x00 }, { 0xAA, 0xFB, 0x00 }, { 0x00, 0xFB, 0x00 },
        { 0x00, 0xA2, 0x38 }, { 0x49, 0xDB, 0x8A }, { 0x30, 0xBA, 0xF3 }, { 0x00, 0x59, 0xF3 },
        { 0x00, 0x00, 0x92 }, { 0x8A, 0x00, 0xD3 }, { 0xD3, 0x00, 0xEB }, { 0xFB, 0x00, 0x92 }
    };
    int index = PersonalData->theme & 15;
    int r = kFavoriteColors[index][0], g = kFavoriteColors[index][1], b = kFavoriteColors[index][2];
    // the dark blue and the dark purple are too dark to read on a dark page: lighten them
    if (r + g + b < 300)
    {
        r += (255 - r) * 90 / 256;
        g += (255 - g) * 90 / 256;
        b += (255 - b) * 90 / 256;
    }
    return Rgb<8, 8, 8>(r, g, b);
}

static void parseModernLook(const JsonDocument& json, ModernLook& look)
{
    static const char* const kStyles[] = { "night", "mist", "handheld" };
    look.style = (ModernStyle)lookupName(json[KEY_STYLE] | "night", kStyles, 3, 0);

    look.followIcon = json["accentFollowsIcon"] | true;

    JsonObjectConst colors = json["colors"];
    if (!colors.isNull())
    {
        look.hasColors = true;
        tryParseAnyColor(colors["background"], look.background);
        look.backgroundBottom = look.background;
        tryParseAnyColor(colors["backgroundBottom"], look.backgroundBottom);
        look.surface = look.background;
        tryParseAnyColor(colors["surface"], look.surface);
        look.surfaceHigh = look.surface;
        tryParseAnyColor(colors["surfaceHigh"], look.surfaceHigh);
        tryParseAnyColor(colors["text"], look.text);
        look.textDim = look.text;
        tryParseAnyColor(colors["textDim"], look.textDim);
        look.outline = look.textDim;
        tryParseAnyColor(colors["outline"], look.outline);
        if (tryParseAnyColor(colors["topFrom"], look.topFrom))
        {
            look.hasTopColors = true;
            look.topTo = look.topFrom;
            tryParseAnyColor(colors["topTo"], look.topTo);
        }
    }

    static const char* const kFocus[] = { "default", "stripe", "ring", "glow", "outline", "block" };
    look.focus = (ModernLook::Focus)lookupName(json["focus"] | "default", kFocus, 6, 0);

    static const char* const kPatterns[] = { "none", "grid", "scanlines", "paper", "blueprint",
        "petals", "waves", "diagonal", "stars", "houndstooth", "polka", "carbon", "lcd" };
    JsonObjectConst pattern = json["pattern"];
    if (!pattern.isNull())
    {
        look.pattern = (ModernLook::Pattern)lookupName(pattern["kind"] | "none", kPatterns,
            (int)ModernLook::Pattern::Count, 0);
        look.patternColor = look.text;
        tryParseAnyColor(pattern["color"], look.patternColor);
        int alpha = pattern["alpha"] | 6;
        look.patternAlpha = alpha < 1 ? 1 : (alpha > 31 ? 31 : alpha);
        int sx = pattern["scrollX"] | 0;
        int sy = pattern["scrollY"] | 0;
        look.patternScrollX = sx < -64 ? -64 : (sx > 64 ? 64 : sx);
        look.patternScrollY = sy < -64 ? -64 : (sy > 64 ? 64 : sy);
    }

    int corner = json["cornerPercent"] | 100;
    look.cornerPercent = corner < 0 ? 0 : (corner > 200 ? 200 : corner);
    int tint = json["accentTint"] | 0;
    look.accentTint = tint < 0 ? 0 : (tint > 80 ? 80 : tint);
}

static std::unique_ptr<ThemeInfo> fromJson(const TCHAR* folderName, const JsonDocument& json)
{
    ThemeType themeType;
    if (!tryParseThemeType(json[KEY_TYPE].as<const char*>(), themeType))
    {
        themeType = ThemeType::Custom;
    }
    ModernLook look;
    if (themeType == ThemeType::Modern)
        parseModernLook(json, look);
    auto themeInfo = std::make_unique<ThemeInfo>(
        folderName,
        themeType,
        json[KEY_NAME] | "",
        json[KEY_DESCRIPTION] | "",
        json[KEY_AUTHOR] | "",
        // "accentFromUserColor": the accent is the DS user's favourite colour, not primaryColor
        (json["accentFromUserColor"] | false)
            ? userAccentColor()
            : parseColor(json[KEY_PRIMARY_COLOR], Rgb<8, 8, 8>(0xFF, 0xFF, 0xFF)),
        // the settings screen goes by this; a modern theme's own look decides it
        themeType == ThemeType::Modern
            ? !look.IsLight()
            : (json[KEY_DARK_THEME] | false)
    );
    themeInfo->SetModernLook(look);
    return themeInfo;
}

std::unique_ptr<ThemeInfo> ThemeInfoFactory::CreateFromThemeFolder(const TCHAR* folderName) const
{
    TCHAR pathBuffer[128];
    mini_snprintf(pathBuffer, sizeof(pathBuffer), "/_pico/themes/%s/theme.json", folderName);

    const auto file = std::make_unique<File>();
    if (file->Open(pathBuffer, FA_READ | FA_OPEN_EXISTING) != FR_OK)
    {
        return nullptr;
    }

    u32 fileSize = file->GetSize();
    if (fileSize == 0)
    {
        return nullptr;
    }

    std::unique_ptr<u8[]> fileData(new(cache_align) u8[fileSize]);
    u8* fileDataPtr = fileData.get();

    u32 bytesRead = 0;
    if (file->Read(fileDataPtr, fileSize, bytesRead) != FR_OK)
    {
        return nullptr;
    }

    DynamicJsonDocument json(JSON_RESERVED_SIZE);
    if (deserializeJson(json, fileDataPtr, fileSize) != DeserializationError::Ok)
    {
        return nullptr;
    }

    return fromJson(folderName, json);
}
