#pragma once
#include <string.h>
#include "FileType.h"
#include "SystemFileIcon.h"
#include "../Theme/IThemeFileIconFactory.h"

/// Text files and pictures, opened by the launcher's own reader and picture viewer
/// when no file association in settings.json names another program for them.
class ViewerFileType : public FileType
{
public:
    static const ViewerFileType sText;
    static const ViewerFileType sPicture;

    /// The icon goes by the type, not the name: the list and the top screen ask with
    /// an empty name.
    std::unique_ptr<FileIcon> CreateFileIcon(const TCHAR* fileName,
        const IThemeFileIconFactory* themeFileIconFactory) const override
    {
        return std::make_unique<SystemFileIcon>(_icon);
    }

    bool OpensInViewer() const override { return true; }

    static const FileType* FindForExtension(const char* extension)
    {
        if (!strcasecmp(extension, "txt"))
            return &sText;
        if (!strcasecmp(extension, "bmp") || !strcasecmp(extension, "png")
            || !strcasecmp(extension, "jpg") || !strcasecmp(extension, "jpeg"))
            return &sPicture;
        return nullptr;
    }

private:
    constexpr ViewerFileType(const char* shortName, FileTypeClassification classification, u32 icon)
        : FileType(shortName, classification), _icon(icon) { }

    u32 _icon;
};
