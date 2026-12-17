#include "common.h"
#include "ClassicColors.h"

namespace classic
{
    static constexpr u16 Rgb(u32 rgb)
    {
        return (u16)(((rgb >> 19) & 31) | (((rgb >> 11) & 31) << 5) | (((rgb >> 3) & 31) << 10));
    }

    // fg, bg, ft, hi, hi_blend, sh: the firmware's table, in its order
    static const Theme kThemes[kThemeCount] =
    {
        { Rgb(0xc5d3ea), Rgb(0xffffff), Rgb(0x0a1428), Rgb(0x6ab0ff), Rgb(0x0d47a1), Rgb(0x8a94a6) }, // Daylight
        { Rgb(0x1e3a8a), Rgb(0x060a18), Rgb(0xf2f6ff), Rgb(0x2a5fdc), Rgb(0x2f6bf0), Rgb(0x7c8db5) }, // Midnight
        { Rgb(0x0b3d1c), Rgb(0x000000), Rgb(0x5cff8f), Rgb(0x0c6b2d), Rgb(0x00a152), Rgb(0x2f8f52) }, // Terminal
        { Rgb(0xf6c1d3), Rgb(0xfff3f7), Rgb(0x2b0a1a), Rgb(0xff86ae), Rgb(0xa3124f), Rgb(0xa58593) }, // Sakura
        { Rgb(0x4a2c00), Rgb(0x100800), Rgb(0xffb938), Rgb(0x704400), Rgb(0xa86a00), Rgb(0x9a6b1e) }, // Amber
        { Rgb(0xb7ddae), Rgb(0xf4fbec), Rgb(0x07240d), Rgb(0x5fc25f), Rgb(0x1b5e20), Rgb(0x7d9c80) }, // Forest
        { Rgb(0x6a2478), Rgb(0x1a0a2e), Rgb(0xffefe0), Rgb(0xb53a08), Rgb(0xc8420a), Rgb(0xb08fa6) }, // Sunset
        { Rgb(0xd9bf97), Rgb(0xf8eee0), Rgb(0x2b1709), Rgb(0xe4953a), Rgb(0x7a3f12), Rgb(0x9b8671) }, // Coffee
        { Rgb(0x0c5c80), Rgb(0x04202f), Rgb(0xe8faff), Rgb(0x0b7a96), Rgb(0x0e9cc0), Rgb(0x6fa3b5) }, // Ocean
        { Rgb(0x3c3c3c), Rgb(0x000000), Rgb(0xffff33), Rgb(0x1010ff), Rgb(0x7070ff), Rgb(0x999933) }, // Contrast
        { Rgb(0xd2c6f0), Rgb(0xf8f4ff), Rgb(0x1e1233), Rgb(0xa98cff), Rgb(0x5b34c7), Rgb(0x9a8eb8) }, // Lavender
        { Rgb(0xafe8d4), Rgb(0xf2fffa), Rgb(0x06291f), Rgb(0x3fcfa2), Rgb(0x0b6b50), Rgb(0x7da99a) }, // Mint
        { Rgb(0x3a3a3c), Rgb(0x151517), Rgb(0xf2f2f7), Rgb(0x5c5c61), Rgb(0xa0a0a8), Rgb(0x8e8e93) }, // Graphite
        { Rgb(0x7a0f1e), Rgb(0x1a0508), Rgb(0xffeaed), Rgb(0xb8182f), Rgb(0xd8344d), Rgb(0xb98a91) }, // Crimson
        { Rgb(0x1b2b6b), Rgb(0x070c26), Rgb(0xffdf70), Rgb(0x34459e), Rgb(0x5468d8), Rgb(0xb8a25a) }, // Royal
        { Rgb(0xffcfb0), Rgb(0xfff5ee), Rgb(0x3a1a0a), Rgb(0xff9e6b), Rgb(0xb5440f), Rgb(0xb08f7c) }, // Peach
        { Rgb(0xc2e4f6), Rgb(0xf5fbff), Rgb(0x06293d), Rgb(0x5cb8ea), Rgb(0x0b5f8f), Rgb(0x7fa3b8) }, // Arctic
        { Rgb(0x3d0b5c), Rgb(0x0a0010), Rgb(0x5cfff5), Rgb(0x8c1486), Rgb(0xb0189f), Rgb(0x4da9a3) }, // Neon
        { Rgb(0x3c4a14), Rgb(0x11130a), Rgb(0xecf3c4), Rgb(0x62771c), Rgb(0x93ac26), Rgb(0x98a36b) }, // Olive
        { Rgb(0xd9d9d1), Rgb(0xf6f6f1), Rgb(0x111111), Rgb(0xa3a39b), Rgb(0x3b3b38), Rgb(0x8c8c86) }, // Ink
    };

    static const char* const kNames[kThemeCount] =
    {
        "Daylight", "Midnight", "Terminal", "Sakura", "Amber", "Forest", "Sunset", "Coffee", "Ocean", "Contrast",
        "Lavender", "Mint", "Graphite", "Crimson", "Royal", "Peach", "Arctic", "Neon", "Olive", "Ink"
    };

    static int sCurrent = 1; // Midnight

    const Theme& GetTheme(int index)
    {
        return kThemes[index >= 0 && index < kThemeCount ? index : 1];
    }

    const char* GetThemeName(int index)
    {
        return kNames[index >= 0 && index < kThemeCount ? index : 1];
    }

    const Theme& Current()
    {
        return kThemes[sCurrent];
    }

    int CurrentIndex()
    {
        return sCurrent;
    }

    void SetCurrent(int index)
    {
        if (index >= 0 && index < kThemeCount)
            sCurrent = index;
    }

    u16 Mix(u16 a, u16 b, int t)
    {
        u32 out = 0;
        for (int shift = 0; shift <= 10; shift += 5)
        {
            int ca = (a >> shift) & 31;
            int cb = (b >> shift) & 31;
            out |= (u32)((ca * (16 - t) + cb * t + 8) / 16) << shift;
        }
        return (u16)out;
    }

    bool IsDark(const Theme& theme)
    {
        return (theme.bg & 31) + ((theme.bg >> 5) & 31) + ((theme.bg >> 10) & 31) < 45;
    }
}
