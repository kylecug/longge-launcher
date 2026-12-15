#pragma once
#include "../material/MaterialMainBackground.h"
#include "../material/MaterialSubBackground.h"
#include "ModernPalette.h"

/// @brief The bottom screen: the theme's color, or its gradient, with its
///        pattern over it, drifting if the theme asks. It also runs the
///        accent blend, once per frame, since it is updated every frame.
class ModernMainBackground : public MaterialMainBackground
{
public:
    ModernMainBackground(const MaterialColorScheme* materialColorScheme, ModernPalette* palette)
        : MaterialMainBackground(materialColorScheme), _materialColorScheme(materialColorScheme)
        , _palette(palette) { }

    ~ModernMainBackground() override;

    void Update() override;
    void Draw(GraphicsContext& graphicsContext) override;
    void VBlank() override;
    void LoadResources(const ITheme& theme, const VramContext& vramContext) override;

private:
    const MaterialColorScheme* _materialColorScheme;
    ModernPalette* _palette;
    bool _patternLoaded = false;
    /// @brief Background 3 shows the 2D background (see Render2D).
    bool _active2D = false;
    /// @brief Which of the two line color tables the dma reads.
    int _front2D = 0;
    /// @brief The colors the tables were made from; a change makes them again.
    u32 _colorsKey2D = 0;
    bool _tableValid2D = false;
    /// @brief The vblank count when the tables last swapped.
    u32 _swapVBlank2D = 0;

    void Update2D();
    void Upload2DTiles();
    void Stop2D();
    u32 _patternPlttOffset = 0;
    /// @brief Drift in 1/16 px, times 60 so 75 Hz can step by 4/5.
    int _scrollX = 0;
    int _scrollY = 0;
};

/// @brief The top screen's gradient behind the file info card, uploaded
///        again whenever the accent moves.
class ModernSubBackground : public MaterialSubBackground
{
public:
    ModernSubBackground(const MaterialColorScheme* materialColorScheme, ModernPalette* palette)
        : MaterialSubBackground(materialColorScheme), _materialColorScheme(materialColorScheme)
        , _palette(palette) { }

    void LoadResources(const ITheme& theme, const VramContext& vramContext) override;
    void VBlank() override;

private:
    const MaterialColorScheme* _materialColorScheme;
    ModernPalette* _palette;

    void UploadGradient();
};
