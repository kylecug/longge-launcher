#include "common.h"
#include <string.h>
#include "UnknownFileType.h"
#include "Nds/NdsFileType.h"
#include "Gba/GbaFileType.h"
#include "ViewerFileType.h"
#include "ExtensionFileTypeProvider.h"

static bool isNdsExtension(const char* extension)
{
    return !strcasecmp(extension, "nds")
        || !strcasecmp(extension, "srl")
        || !strcasecmp(extension, "dsi");
}

static bool isGbaExtension(const char* extension)
{
    return !strcasecmp(extension, "gba")
        || !strcasecmp(extension, "agb");
}

// A file opened through a file association counts as a game, so the roms of any system
// the user sets up an emulator for can be marked, deleted and randomly picked. Only these
// are known not to be games: text, pictures, video and music. An association missing
// here only gains buttons it does not need, while a rom left out could never be marked.
static bool isNonGameExtension(const char* extension)
{
    static const char* const kNonGameExtensions[] =
    {
        "txt",
        "bmp", "png", "jpg", "jpeg", "gif",
        "dpg", "avi",
        "mp3", "ogg", "wav", "mod", "xm", "mid", "nsf"
    };
    for (const char* nonGameExtension : kNonGameExtensions)
    {
        if (!strcasecmp(extension, nonGameExtension))
        {
            return true;
        }
    }
    return false;
}

// The emulators a rom opens with when settings.json doesn't name one for its extension.
// They are the usual DS emulators, under the names TWiLight Menu++ gives them, in one
// folder. A file association in settings.json for the same extension wins. These are
// not written to settings.json, so they stay out of the user's way there.
static const FileAssociation sBuiltinFileAssociations[] =
{
    { "gb", "/_pico/emulators/GameYob.nds" },
    { "gbc", "/_pico/emulators/GameYob.nds" },
    { "sgb", "/_pico/emulators/GameYob.nds" },
    { "nes", "/_pico/emulators/nesDS.nds" },
    { "fds", "/_pico/emulators/nesDS.nds" },
    { "sms", "/_pico/emulators/S8DS.nds" },
    { "gg", "/_pico/emulators/S8DS.nds" },
    { "sg", "/_pico/emulators/S8DS.nds" },
    { "sc", "/_pico/emulators/S8DS.nds" },
    { "ws", "/_pico/emulators/NitroSwan.nds" },
    { "wsc", "/_pico/emulators/NitroSwan.nds" },
    { "pc2", "/_pico/emulators/NitroSwan.nds" },
    { "ngp", "/_pico/emulators/NGPDS.nds" },
    { "ngc", "/_pico/emulators/NGPDS.nds" },
    { "pce", "/_pico/emulators/NitroGrafx.nds" },
    { "sgx", "/_pico/emulators/NitroGrafx.nds" },
    { "sfc", "/_pico/emulators/SNEmulDS.nds" },
    { "smc", "/_pico/emulators/SNEmulDS.nds" },
    { "md", "/_pico/emulators/PicoDriveTWL.nds" },
    { "gen", "/_pico/emulators/PicoDriveTWL.nds" },
    { "smd", "/_pico/emulators/PicoDriveTWL.nds" },
    { "sv", "/_pico/emulators/WasabiDS.nds" },
    { "a26", "/_pico/emulators/StellaDS.nds" },
    { "a78", "/_pico/emulators/A7800DS.nds" },
    { "col", "/_pico/emulators/ColecoDS.nds" },
    { "int", "/_pico/emulators/NINTV-DS.nds" },
};

ExtensionFileTypeProvider::ExtensionFileTypeProvider(const AppSettings& appSettings)
    : _appSettings(appSettings)
{
    _customFileTypes = std::make_unique_for_overwrite<CustomFileType[]>(appSettings.numberOfFileAssociations);
    for (u32 i = 0; i < appSettings.numberOfFileAssociations; i++)
    {
        const FileType* baseFileType = nullptr;
        if (isGbaExtension(appSettings.fileAssociations[i].extension))
        {
            baseFileType = &GbaFileType::sInstance;
        }
        _customFileTypes[i] = CustomFileType(&appSettings.fileAssociations[i], baseFileType,
            isNonGameExtension(appSettings.fileAssociations[i].extension)
                ? FileTypeClassification::Misc
                : FileTypeClassification::Game);
    }
    constexpr u32 builtinCount = sizeof(sBuiltinFileAssociations) / sizeof(sBuiltinFileAssociations[0]);
    _builtinFileTypes = std::make_unique_for_overwrite<CustomFileType[]>(builtinCount);
    for (u32 i = 0; i < builtinCount; i++)
    {
        _builtinFileTypes[i] = CustomFileType(&sBuiltinFileAssociations[i], nullptr, FileTypeClassification::Game);
    }
}

const FileType* ExtensionFileTypeProvider::GetFileType(const TCHAR* path) const
{
    const char* extension = strrchr(path, '.');
    if (extension)
    {
        extension++; // skip over dot

        if (isNdsExtension(extension))
        {
            return &NdsFileType::sInstance;
        }

        for (u32 i = 0; i < _appSettings.numberOfFileAssociations; i++)
        {
            // the association's own extension: an agb one has the short name "gba"
            if (!strcasecmp(extension, _appSettings.fileAssociations[i].extension))
            {
                return &_customFileTypes[i];
            }
        }

        for (u32 i = 0; i < sizeof(sBuiltinFileAssociations) / sizeof(sBuiltinFileAssociations[0]); i++)
        {
            if (!strcasecmp(extension, sBuiltinFileAssociations[i].extension.GetString()))
            {
                return &_builtinFileTypes[i];
            }
        }

        // the launcher's own reader and picture viewer, when nothing above claims them
        const FileType* viewerFileType = ViewerFileType::FindForExtension(extension);
        if (viewerFileType)
        {
            return viewerFileType;
        }
    }

    return &UnknownFileType::sInstance;
}