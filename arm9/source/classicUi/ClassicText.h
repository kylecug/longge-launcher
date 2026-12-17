#pragma once
#include "common.h"
#include "gui/font/nitroFont2.h"

/// @brief Text for the classic interface: the launcher's NFT2 fonts (with the CJK fallback
///        font) drawn as coverage (0 to 15 a pixel) into a byte canvas, which the screens then
///        turn into 4bpp background tiles with a ramp of the colours under the text.
namespace classic
{
    struct Coverage
    {
        u8* pixels;
        int width;
        int height;

        void Clear() const;
    };

    /// @brief Decodes UTF-8 into UTF-16, cut to \p max units including the terminator.
    void Utf8To16(const char* text, char16_t* out, int max);

    /// @brief Width of the text in pixels.
    int Measure(const nft2_header_t* font, const char16_t* text);
    int Measure(const nft2_header_t* font, const char* text);

    /// @brief The height of a line of the font.
    int LineHeight(const nft2_header_t* font);

    /// @brief Draws the text with the top of its line at \p y. Pixels left of \p clipLeft or
    ///        from \p clipRight on are not drawn. Returns the x after the text.
    int Draw(const Coverage& canvas, const nft2_header_t* font, const char16_t* text, int x, int y,
        int clipLeft = 0, int clipRight = 0x7FFF);

    /// @brief Draws the text cut with "..." when it is wider than \p maxWidth. Returns its width.
    int DrawFit(const Coverage& canvas, const nft2_header_t* font, const char16_t* text, int x, int y, int maxWidth);

    /// @brief Draws the end of the text when it is too wide: "..." then as much of its end as fits
    ///        (paths). Returns its width.
    int DrawFitEnd(const Coverage& canvas, const nft2_header_t* font, const char16_t* text, int x, int y, int maxWidth);
}
