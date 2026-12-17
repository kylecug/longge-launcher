#pragma once
#include "MaterialFileIcon.h"
#include "largeFileIcon.h"
#include "themes/material/MaterialColorScheme.h"

class MaterialGenericFileIcon : public MaterialFileIcon
{
public:
    MaterialGenericFileIcon(const TCHAR* name, const MaterialColorScheme* materialColorScheme,
        const IFontRepository* fontRepository)
        : MaterialFileIcon(name, materialColorScheme, fontRepository) { }

protected:
    const void* GetIconTiles() const override
    {
        return largeFileIconTiles;
    }

    Rgb<8, 8, 8> GetIconColor() const override
    {
        // a folder in the theme's selection colour, a file in its grey: they show on the light themes too
        return ClassicIconRgb(classic::Current().sh);
    }

    Rgb<8, 8, 8> GetTextColor() const override
    {
        return ClassicIconRgb(classic::Current().bg);
    }

    int GetTextYOffset() const override { return 8; }
};
