#pragma once
#include "FileType.h"
#include "SystemFileIcon.h"

/// A file the launcher has no use for. The list leaves it out unless START, Unknown is on,
/// and then it shows with the plain document icon (19 in systemIcons.h) and nothing opens it.
class UnknownFileType : public FileType
{
public:
    static const UnknownFileType sInstance;

    std::unique_ptr<FileIcon> CreateFileIcon(const TCHAR* fileName,
        const IThemeFileIconFactory* themeFileIconFactory) const override
    {
        return std::make_unique<SystemFileIcon>(19);
    }

private:
    constexpr UnknownFileType()
        : FileType("other", FileTypeClassification::Unknown) { }
};
