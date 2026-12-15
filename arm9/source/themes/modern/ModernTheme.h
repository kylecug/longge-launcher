#pragma once
#include "../Theme.h"
#include "../DefaultFontRepository.h"
#include "romBrowser/Theme/Material/MaterialThemeFileIconFactory.h"
#include "romBrowser/Theme/Modern/ModernRomBrowserViewFactory.h"
#include "ModernBackgrounds.h"
#include "ModernPalette.h"

/// @brief The modern themes: night (dark), mist (light) and handheld
///        (graphite with an accent ring). Their accent follows the icon of
///        the focused game.
class ModernTheme : public Theme
{
    ModernPalette _palette;
    MaterialThemeFileIconFactory _themeFileIconFactory;
    ModernRomBrowserViewFactory _romBrowserViewFactory;
    DefaultFontRepository _fontRepository;
public:
    ModernTheme(const TCHAR* folderName, const Rgb<8, 8, 8>& accent, ModernStyle style)
        : Theme(folderName, accent, style != ModernStyle::Mist)
        , _palette(style, accent, &_materialColorScheme)
        , _themeFileIconFactory(&_materialColorScheme, &_fontRepository)
        , _romBrowserViewFactory(&_materialColorScheme, &_fontRepository, &_palette) { }

    const IFontRepository* GetFontRepository() const override { return &_fontRepository; }
    const IThemeFileIconFactory* GetThemeFileIconFactory() const override { return &_themeFileIconFactory; }
    const IRomBrowserViewFactory* GetRomBrowserViewFactory() const override { return &_romBrowserViewFactory; }

    std::unique_ptr<IThemeBackground> CreateRomBrowserTopBackground() const override
    {
        return std::make_unique<ModernSubBackground>(&_materialColorScheme, const_cast<ModernPalette*>(&_palette));
    }

    std::unique_ptr<IThemeBackground> CreateRomBrowserBottomBackground() const override
    {
        return std::make_unique<ModernMainBackground>(&_materialColorScheme, const_cast<ModernPalette*>(&_palette));
    }

    void LoadRomBrowserResources(const VramContext& mainVramContext, const VramContext& subVramContext) override;
};
