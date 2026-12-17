#pragma once
#include "common.h"

/// @brief The colours of the classic interface, taken from the Longge SC firmware's menu
///        (longge-sc src/settings.c): six colours a theme, and the same ways of mixing them
///        into the bar gloss, the page gradient and the shades of the selection bar.
namespace classic
{
    /// @brief One theme: bars and frames, the page, the text, highlights and buttons, the
    ///        selection bar, and what is disabled or secondary.
    struct Theme
    {
        u16 fg;
        u16 bg;
        u16 ft;
        u16 hi;
        u16 hiBlend;
        u16 sh;
    };

    constexpr int kThemeCount = 20;

    /// @brief The themes in the firmware's order (Daylight, Midnight, Terminal, ...).
    const Theme& GetTheme(int index);
    /// @brief The theme's name, for the settings.
    const char* GetThemeName(int index);

    /// @brief The theme in use.
    const Theme& Current();
    int CurrentIndex();
    void SetCurrent(int index);

    /// @brief Mixes two BGR555 colours channel by channel, \p t from 0 (a) to 16 (b),
    ///        rounded as the firmware does.
    u16 Mix(u16 a, u16 b, int t);

    /// @brief Whether the page is dark (the firmware's test: R+G+B of the page under 45).
    bool IsDark(const Theme& theme);

    constexpr u16 kWhite = 0x7FFF;
    constexpr u16 kBlack = 0x0000;
}
