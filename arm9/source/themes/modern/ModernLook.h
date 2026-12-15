#pragma once
#include "common.h"
#include "core/math/Rgb.h"
#include "ModernStyle.h"

/// @brief Everything a modern theme's theme.json can say about its look. A
///        theme that only names a "style" gets that style's own colors; the
///        rest of the keys let a theme set its own colors, a background
///        gradient and pattern, how the focused row is marked and how round
///        the corners are.
struct ModernLook
{
    enum class Pattern : u8
    {
        None,
        Grid,
        Scanlines,
        Paper,
        Blueprint,
        Petals,
        Waves,
        Diagonal,
        Stars,
        Houndstooth,
        Polka,
        Carbon,
        Lcd,
        Count
    };

    enum class Focus : u8
    {
        /// @brief The style's own choice.
        Default,
        Stripe,
        Ring,
        Glow,
        Outline,
        Block
    };

    ModernStyle style = ModernStyle::Night;
    /// @brief Whether the accent follows the focused game's icon.
    bool followIcon = true;
    /// @brief Whether the colors below were given; otherwise the style's own.
    bool hasColors = false;
    bool hasTopColors = false;
    Focus focus = Focus::Default;
    Pattern pattern = Pattern::None;
    /// @brief 1..31: how strongly the pattern shows.
    u8 patternAlpha = 6;
    /// @brief Pattern drift in 1/16 px per frame (at 60 Hz).
    s8 patternScrollX = 0;
    s8 patternScrollY = 0;
    /// @brief Corner roundness, 100 = the usual.
    u8 cornerPercent = 100;
    /// @brief How much accent tints the icon tile and selected rows, percent.
    u8 accentTint = 0;

    Rgb<8, 8, 8> background;        // top of the bottom screen
    Rgb<8, 8, 8> backgroundBottom;  // bottom of the bottom screen
    Rgb<8, 8, 8> surface;           // cards, sheets
    Rgb<8, 8, 8> surfaceHigh;       // raised parts
    Rgb<8, 8, 8> text;
    Rgb<8, 8, 8> textDim;
    Rgb<8, 8, 8> outline;
    Rgb<8, 8, 8> patternColor;
    Rgb<8, 8, 8> topFrom;
    Rgb<8, 8, 8> topTo;

    /// @brief Whether the theme reads as light (dark text on a light ground).
    bool IsLight() const
    {
        if (!hasColors)
            return style == ModernStyle::Mist;
        int luma = (background.r * 77 + background.g * 150 + background.b * 29) >> 8;
        return luma >= 140;
    }
};
