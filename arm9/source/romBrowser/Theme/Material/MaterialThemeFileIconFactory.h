#pragma once
#include "../IThemeFileIconFactory.h"
#include "MaterialFolderIcon.h"
#include "MaterialGenericFileIcon.h"
#include "MaterialNdsFileIcon.h"
#include "MaterialThemeFileIcon.h"
#include "../../FileType/ClassicFileIcon.h"

class MaterialColorScheme;
class IFontRepository;

class MaterialThemeFileIconFactory : public IThemeFileIconFactory
{
public:
    explicit MaterialThemeFileIconFactory(const MaterialColorScheme* materialColorScheme,
        const IFontRepository* fontRepository)
        : _materialColorScheme(materialColorScheme), _fontRepository(fontRepository) { }

    std::unique_ptr<FileIcon> CreateFolderIcon(const TCHAR* name) const override
    {
        return std::make_unique<ClassicFileIcon>(CLASSIC_ICON_FOLDER);
    }

    std::unique_ptr<FileIcon> CreateGenericFileIcon(const TCHAR* name) const override
    {
        return std::make_unique<ClassicFileIcon>(CLASSIC_ICON_FILE);
    }

    std::unique_ptr<FileIcon> CreateNdsFileIcon(const TCHAR* name) const override
    {
        return std::make_unique<ClassicFileIcon>(CLASSIC_ICON_NDS);
    }

    std::unique_ptr<FileIcon> CreateThemeFileIcon() const override
    {
        return std::make_unique<MaterialThemeFileIcon>(_materialColorScheme, _fontRepository);
    }

private:
    const MaterialColorScheme* _materialColorScheme;
    const IFontRepository* _fontRepository;
};
