#pragma once
#include "gui/font/nitroFont2.h"

/// @brief A 15 bit colour with the opaque bit a 16 bit bitmap BG needs.
constexpr u16 Rgb15(int r, int g, int b)
{
    return (u16)(0x8000 | (r & 31) | ((g & 31) << 5) | ((b & 31) << 10));
}

/// @brief Decodes UTF-8 to UTF-16 (BMP only), NUL terminated.
/// @return The number of characters written, without the NUL.
int gbaText_utf8ToUtf16(const char* src, char16_t* dst, int dstLength);

/// @brief Whether every character of the UTF-8 text has a glyph in the font
///        or in the fallback font.
bool gbaText_canRender(const nft2_header_t* font, const char* utf8);

/// @brief Width of the UTF-8 text in pixels.
int gbaText_measure(const nft2_header_t* font, const char* utf8);

enum class GbaTextAlign { Left, Center, Right };

/// @brief Draws UTF-8 text antialiased onto a 256 px wide 16 bit bitmap.
/// @param fb The bitmap, 256 px per row.
/// @param x Left edge for Left, centre for Center, right edge for Right.
/// @param y Top of the line.
/// @param maxWidth Glyphs past this width are left out.
void gbaText_draw(vu16* fb, int fbHeight, int x, int y, int maxWidth, const char* utf8,
    u16 color, const nft2_header_t* font, GbaTextAlign align = GbaTextAlign::Left);

/// @brief Fills a rectangle of a 256 px wide 16 bit bitmap.
void gbaFill(vu16* fb, int x, int y, int w, int h, u16 color);

/// @brief Mixes two 15 bit colours, amount 0..256 of b.
u16 gbaMix(u16 a, u16 b, int amount);
