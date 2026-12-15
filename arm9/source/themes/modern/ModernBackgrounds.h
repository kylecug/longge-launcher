#pragma once
#include "../material/MaterialMainBackground.h"
#include "../material/MaterialSubBackground.h"
#include "ModernPalette.h"

/// @brief The bottom screen's plain color; it also runs the accent blend,
///        once per frame, since it is updated every frame.
class ModernMainBackground : public MaterialMainBackground
{
public:
    ModernMainBackground(const MaterialColorScheme* materialColorScheme, ModernPalette* palette)
        : MaterialMainBackground(materialColorScheme), _palette(palette) { }

    void Update() override { _palette->Tick(); }

private:
    ModernPalette* _palette;
};

/// @brief The top screen's gradient behind the file info card, uploaded
///        again whenever the accent moves.
class ModernSubBackground : public MaterialSubBackground
{
public:
    ModernSubBackground(const MaterialColorScheme* materialColorScheme, ModernPalette* palette)
        : MaterialSubBackground(materialColorScheme), _materialColorScheme(materialColorScheme)
        , _palette(palette) { }

    void VBlank() override;

private:
    const MaterialColorScheme* _materialColorScheme;
    ModernPalette* _palette;
};
