#pragma once
#include "../../FileType/FileIcon.h"
#include "core/math/Rgb.h"
#include "classicUi/ClassicColors.h"

/// @brief A classic UI colour (BGR555) as an 8 bit colour, for the icons' palettes.
inline Rgb<8, 8, 8> ClassicIconRgb(u16 c)
{
    return Rgb<8, 8, 8>((c & 31) << 3, ((c >> 5) & 31) << 3, ((c >> 10) & 31) << 3);
}

class MaterialColorScheme;
class IFontRepository;

class MaterialFileIcon : public FileIcon
{
public:
    MaterialFileIcon(const TCHAR* name, const MaterialColorScheme* materialColorScheme,
        const IFontRepository* fontRepository);

    void UploadGraphics() override;
    void Draw(GraphicsContext& graphicsContext, const Rgb<8, 8, 8>& backgroundColor) override;

protected:
    const MaterialColorScheme* _materialColorScheme;
    const IFontRepository* _fontRepository;

    virtual const void* GetIconTiles() const = 0;
    virtual Rgb<8, 8, 8> GetIconColor() const = 0;
    virtual Rgb<8, 8, 8> GetTextColor() const = 0;
    virtual int GetTextYOffset() const = 0;

private:
    char16_t _displayName[4];
};
