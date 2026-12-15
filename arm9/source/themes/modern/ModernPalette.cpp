#include "common.h"
#include "core/math/RgbMixer.h"
#include "themes/material/MaterialColorScheme.h"
#include "ModernPalette.h"

#define BLEND_FRAMES    10

using Rgb8 = Rgb<8, 8, 8>;

static Rgb8 mix(const Rgb8& a, const Rgb8& b, int percent)
{
    return RgbMixer::Lerp(a, b, percent, 100);
}

/// @brief Darkens a color until it is dark enough to carry white text and to
///        stand out on a light background.
static Rgb8 deepen(const Rgb8& color)
{
    // rough luma, 0..255
    int luma = (color.r * 77 + color.g * 150 + color.b * 29) >> 8;
    if (luma <= 120)
        return color;
    return Rgb8(color.r * 120 / luma, color.g * 120 / luma, color.b * 120 / luma);
}

ModernPalette::ModernPalette(const ModernLook& look, const Rgb8& defaultAccent, MaterialColorScheme* scheme)
    : _look(look), _defaultAccent(defaultAccent), _from(defaultAccent), _to(defaultAccent)
    , _current(defaultAccent), _step(BLEND_FRAMES), _subScreenDirty(true), _scheme(scheme)
{
    ApplyFixedColors();
    ApplyAccent(_current);
}

void ModernPalette::SetTarget(const Rgb8& requested)
{
    // a theme with its own fixed accent keeps it whatever the icon
    const Rgb8 accent = _look.followIcon ? requested : _defaultAccent;
    if (accent.r == _to.r && accent.g == _to.g && accent.b == _to.b)
        return;
    _from = _current;
    _to = accent;
    _step = 0;
}

void ModernPalette::Tick()
{
    if (_step >= BLEND_FRAMES)
        return;
    _step++;
    // ease out: quick at first, settling at the end
    int t = BLEND_FRAMES - _step;
    int eased = BLEND_FRAMES * BLEND_FRAMES - t * t;
    _current = RgbMixer::Lerp(_from, _to, eased, BLEND_FRAMES * BLEND_FRAMES);
    ApplyAccent(_current);
}

void ModernPalette::ApplyFixedColors()
{
    auto& s = *_scheme;
    if (_look.hasColors)
    {
        s.inverseOnSurface = _look.background;
        s.surfaceBright = _look.surface;
        s.surfaceContainerHighest = _look.surfaceHigh;
        s.onSurface = _look.text;
        s.onSurfaceVariant = _look.textDim;
        s.outline = _look.outline;
        s.scrim = Rgb8(0, 0, 0);
        return;
    }
    switch (_look.style)
    {
        case ModernStyle::Night:
        {
            s.inverseOnSurface = Rgb8(18, 20, 26);
            s.surfaceBright = Rgb8(42, 46, 58);
            s.surfaceContainerHighest = Rgb8(42, 46, 58);
            s.onSurface = Rgb8(232, 234, 240);
            s.onSurfaceVariant = Rgb8(150, 156, 172);
            s.outline = Rgb8(86, 92, 108);
            s.scrim = Rgb8(0, 0, 0);
            break;
        }
        case ModernStyle::Mist:
        {
            s.inverseOnSurface = Rgb8(242, 244, 247);
            s.surfaceBright = Rgb8(255, 255, 255);
            s.surfaceContainerHighest = Rgb8(226, 229, 235);
            s.onSurface = Rgb8(28, 30, 36);
            s.onSurfaceVariant = Rgb8(96, 102, 114);
            s.outline = Rgb8(160, 166, 176);
            s.scrim = Rgb8(0, 0, 0);
            break;
        }
        case ModernStyle::Handheld:
        {
            s.inverseOnSurface = Rgb8(45, 45, 48);
            s.surfaceBright = Rgb8(62, 62, 66);
            s.surfaceContainerHighest = Rgb8(78, 78, 84);
            s.onSurface = Rgb8(236, 236, 236);
            s.onSurfaceVariant = Rgb8(166, 166, 172);
            s.outline = Rgb8(110, 110, 116);
            s.scrim = Rgb8(0, 0, 0);
            break;
        }
    }
}

void ModernPalette::ApplyAccent(const Rgb8& accent)
{
    auto& s = *_scheme;
    if (_look.IsLight())
    {
        const Rgb8 white(255, 255, 255);
        const Rgb8 deep = deepen(accent);
        s.primary = deep;
        s.onPrimary = white;
        s.secondaryContainer = mix(s.surfaceBright, accent, 24);
        s.onSecondaryContainer = s.onSurface;
        s.mainIconBg = mix(s.inverseOnSurface, accent, _look.accentTint ? _look.accentTint : 22);
        s.tertiary = deep;
        s.onTertiary = white;
        s.tertiaryContainer = mix(s.surfaceBright, accent, 30);
        s.onTertiaryContainer = s.onSurface;
    }
    else
    {
        const Rgb8 dark(16, 16, 20);
        const Rgb8 light(246, 246, 250);
        s.primary = accent;
        s.onPrimary = dark;
        s.secondaryContainer = mix(s.surfaceBright, accent, 26);
        s.onSecondaryContainer = _look.hasColors ? _look.text : light;
        s.mainIconBg = mix(s.inverseOnSurface, accent,
            _look.accentTint ? _look.accentTint : (_look.style == ModernStyle::Night ? 30 : 24));
        s.tertiary = accent;
        s.onTertiary = dark;
        s.tertiaryContainer = mix(s.surfaceBright, accent, 34);
        s.onTertiaryContainer = _look.hasColors ? _look.text : light;
    }
    _subScreenDirty = true;
}
