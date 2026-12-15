#pragma once
#include "FileType.h"
#include "services/settings/FileAssociation.h"
#include "../Theme/IThemeFileIconFactory.h"
#include "SystemFileIcon.h"

/// @brief Class representing a custom (user provided) file type.
class CustomFileType : public FileType
{
public:
    CustomFileType()
        : FileType(nullptr, FileTypeClassification::Unknown) { }

    explicit CustomFileType(const FileAssociation* fileAssociation)
        : CustomFileType(fileAssociation, nullptr) { }

    /// @param classification Used only when there is no \p baseFileType, which otherwise
    ///        decides (so .gba stays a game). Favorites, completed, delete, the random
    ///        pick and the folder's game count all gate on Game.
    CustomFileType(const FileAssociation* fileAssociation, const FileType* baseFileType,
        FileTypeClassification classification = FileTypeClassification::Misc)
        : FileType(
            baseFileType != nullptr ? baseFileType->GetShortName() : fileAssociation->extension.GetString(),
            baseFileType != nullptr ? baseFileType->GetClassification() : classification)
        , _fileAssociation(fileAssociation), _baseFileType(baseFileType) { }

    std::unique_ptr<FileIcon> CreateFileIcon(const TCHAR* fileName,
        const IThemeFileIconFactory* themeFileIconFactory) const override
    {
        if (_baseFileType != nullptr)
            return _baseFileType->CreateFileIcon(fileName, themeFileIconFactory);
        // roms of the systems with a built-in icon, text files and pictures
        int icon = SystemFileIcon::FindIconForExtension(_fileAssociation->extension.GetString());
        if (icon >= 0)
            return std::make_unique<SystemFileIcon>(icon);
        return themeFileIconFactory->CreateGenericFileIcon(fileName);
    }

    FileCover* CreateFileCover(const TCHAR* fileName) const override
    {
        return _baseFileType != nullptr
            ? _baseFileType->CreateFileCover(fileName)
            : FileType::CreateFileCover(fileName);
    };

    InternalFileInfo* CreateInternalFileInfo(const FastFileRef& fastFileRef) const override
    {
        return _baseFileType != nullptr
            ? _baseFileType->CreateInternalFileInfo(fastFileRef)
            : nullptr;
    }

    bool HasKnownSave() const override
    {
        return _baseFileType != nullptr && _baseFileType->HasKnownSave();
    }

    const char* GetApplicationPath() const override { return _fileAssociation->applicationPath.GetString(); }

    bool TrySetLaunchParameters(pload_params_t* launchParameters, const char* filePath) const override
    {
        StringUtil::Copy(launchParameters->romPath, _fileAssociation->applicationPath, sizeof(launchParameters->romPath));
        u32 length = StringUtil::Copy(launchParameters->arguments, filePath, sizeof(launchParameters->arguments));
        launchParameters->argumentsLength = length + 1;
        return true;
    }

private:
    const FileAssociation* _fileAssociation;
    const FileType* _baseFileType = nullptr;
};
