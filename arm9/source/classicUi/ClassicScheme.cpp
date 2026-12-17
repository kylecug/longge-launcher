#include "common.h"
#include "ClassicColors.h"
#include "ClassicScheme.h"

namespace classic
{
    static Rgb<8, 8, 8> To888(u16 c)
    {
        int r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
        return Rgb<8, 8, 8>((r << 3) | (r >> 2), (g << 3) | (g >> 2), (b << 3) | (b >> 2));
    }

    void ApplyToScheme(MaterialColorScheme& scheme)
    {
        const Theme& t = Current();
        scheme.primary = To888(t.hiBlend);
        scheme.onPrimary = To888(t.ft);
        scheme.secondaryContainer = To888(t.fg);
        scheme.onSecondaryContainer = To888(t.ft);
        scheme.tertiary = To888(t.hi);
        scheme.onTertiary = To888(t.ft);
        scheme.tertiaryContainer = To888(Mix(t.bg, t.fg, 8));
        scheme.onTertiaryContainer = To888(t.ft);
        scheme.surfaceBright = To888(Mix(t.bg, t.fg, 6));
        scheme.inverseOnSurface = To888(t.bg);
        scheme.onSurface = To888(t.ft);
        scheme.onSurfaceVariant = To888(t.sh);
        scheme.mainIconBg = To888(Mix(t.bg, t.fg, 8));
        scheme.surfaceContainerHighest = To888(t.fg);
        scheme.scrim = Rgb<8, 8, 8>(0, 0, 0);
        scheme.outline = To888(t.sh);
    }
}
