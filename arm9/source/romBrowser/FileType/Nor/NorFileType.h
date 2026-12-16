#pragma once
#include "../FileType.h"
#include "core/StringUtil.h"
#include "../../Theme/IThemeFileIconFactory.h"
#include "../SystemFileIcon.h"

/// @brief A game kept in the Supercard's NOR flash: listed on the NOR page, with no file behind it.
class NorFileType : public FileType
{
public:
    static const NorFileType sInstance;

    std::unique_ptr<FileIcon> CreateFileIcon(const TCHAR* fileName,
        const IThemeFileIconFactory* themeFileIconFactory) const override
    {
        int icon = SystemFileIcon::FindIconForExtension("gba");
        return icon >= 0 ? std::make_unique<SystemFileIcon>(icon) : themeFileIconFactory->CreateGenericFileIcon(fileName);
    }

private:
    constexpr NorFileType()
        : FileType("nor", FileTypeClassification::Game) { }
};
