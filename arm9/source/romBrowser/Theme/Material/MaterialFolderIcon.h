#pragma once
#include "MaterialFileIcon.h"
#include "largeFolderIcon.h"
#include "themes/material/MaterialColorScheme.h"

class MaterialFolderIcon : public MaterialFileIcon
{
public:
    MaterialFolderIcon(const TCHAR* name, const MaterialColorScheme* materialColorScheme,
        const IFontRepository* fontRepository)
        : MaterialFileIcon(name, materialColorScheme, fontRepository) { }

protected:
    const void* GetIconTiles() const override
    {
        return largeFolderIconTiles;
    }

    Rgb<8, 8, 8> GetIconColor() const override
    {
        // the classic yellow folder, the same on every theme (a theme-coloured one vanished on the light themes)
        return Rgb<8, 8, 8>(255, 200, 48);
    }

    Rgb<8, 8, 8> GetTextColor() const override
    {
        return Rgb<8, 8, 8>(110, 72, 0);
    }

    int GetTextYOffset() const override { return 10; }
};
