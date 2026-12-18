#pragma once
#include "FileType.h"
#include "SystemFileIcon.h"
#include "systemIcons.h"

/// A file the launcher has no use for. The list leaves it out unless START, Unknown is on,
/// and then it shows with the grey "?" page (SYSTEM_ICON_UNKNOWN) and nothing opens it.
class UnknownFileType : public FileType
{
public:
    static const UnknownFileType sInstance;

    std::unique_ptr<FileIcon> CreateFileIcon(const TCHAR* fileName,
        const IThemeFileIconFactory* themeFileIconFactory) const override
    {
        return std::make_unique<SystemFileIcon>(SYSTEM_ICON_UNKNOWN);
    }

private:
    constexpr UnknownFileType()
        : FileType("other", FileTypeClassification::Unknown) { }
};
