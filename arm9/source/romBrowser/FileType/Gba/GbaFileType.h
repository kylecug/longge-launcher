#pragma once
#include "../FileType.h"
#include "GbaInternalFileInfo.h"
#include "core/StringUtil.h"
#include "../../Theme/IThemeFileIconFactory.h"
#include "../SystemFileIcon.h"

/// @brief File type for gba roms.
class GbaFileType : public FileType
{
public:
    static const GbaFileType sInstance;

    std::unique_ptr<FileIcon> CreateFileIcon(const TCHAR* fileName,
        const IThemeFileIconFactory* themeFileIconFactory) const override
    {
        int icon = SystemFileIcon::FindIconForExtension("gba");
        return icon >= 0 ? std::make_unique<SystemFileIcon>(icon) : themeFileIconFactory->CreateGenericFileIcon(fileName);
    }

    InternalFileInfo* CreateInternalFileInfo(const FastFileRef& fastFileRef) const override
    {
        return new GbaInternalFileInfo(fastFileRef);
    }

    bool HasKnownSave() const override { return true; }

private:
    constexpr GbaFileType()
        : FileType("gba", FileTypeClassification::Game) { }
};