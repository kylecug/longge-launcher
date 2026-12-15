#pragma once
#include "core/math/Rgb.h"
#include "ModernLook.h"

struct MaterialColorScheme;

/// @brief Keeps the modern theme's colors: the fixed ones of its style, and
///        the accent, which follows the focused game's icon. A new accent is
///        blended in over a few frames, and the color scheme is rewritten
///        each frame of the blend, so everything drawn from it follows.
class ModernPalette
{
public:
    ModernPalette(const ModernLook& look, const Rgb<8, 8, 8>& defaultAccent, MaterialColorScheme* scheme);

    /// @brief Starts blending toward the given accent.
    void SetTarget(const Rgb<8, 8, 8>& accent);

    /// @brief Starts blending back to the theme's own accent.
    void ResetTarget() { SetTarget(_defaultAccent); }

    /// @brief Advances the blend by one frame; call once per frame.
    void Tick();

    /// @brief Whether the colors changed since the last call; for the top
    ///        screen, whose gradient palette has to be uploaded again.
    bool ConsumeSubScreenChange()
    {
        bool changed = _subScreenDirty;
        _subScreenDirty = false;
        return changed;
    }

    constexpr ModernStyle GetStyle() const { return _look.style; }
    constexpr const ModernLook& GetLook() const { return _look; }

private:
    ModernLook _look;
    Rgb<8, 8, 8> _defaultAccent;
    Rgb<8, 8, 8> _from;
    Rgb<8, 8, 8> _to;
    Rgb<8, 8, 8> _current;
    int _step;
    bool _subScreenDirty;
    MaterialColorScheme* _scheme;

    void ApplyFixedColors();
    void ApplyAccent(const Rgb<8, 8, 8>& accent);
};
