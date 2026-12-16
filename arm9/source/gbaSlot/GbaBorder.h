#pragma once
#include "gui/font/nitroFont2.h"

/// @brief What goes into the 16 px above and below the GBA picture.
struct GbaBorderInfo
{
    const nft2_header_t* font = nullptr;
    /// @brief Draw the texts at all.
    bool showInfo = true;
    const char* topLeft = "";
    const char* topRight = "";
    const char* bottomLeft = "";
    const char* bottomRight = "";
    /// @brief Shown in the middle of the bottom margin instead of the two
    ///        bottom texts when set (the birthday wish).
    const char* bottomCenter = nullptr;
    /// @brief The NDS favourite colour as 8 bit RGB.
    u8 accentR = 0x30, accentG = 0x60, accentB = 0xC0;
    /// @brief Scatter confetti over the border.
    bool confetti = false;
    /// @brief Draw the battery text in warning colour.
    bool warnBottomLeft = false;
};

/// @brief The GBA picture sits 1:1 in the middle of the 256x192 screen.
#define GBA_PICTURE_X   8
#define GBA_PICTURE_Y   16
#define GBA_PICTURE_W   240
#define GBA_PICTURE_H   160

/// @brief Draws the border into a 256x192 16 bit bitmap.
/// @param dst The bitmap (RAM or VRAM).
/// @param frame 0 or 1: the two frames the console alternates in GBA mode
///        get opposite dithering, which smooths the gradient.
/// @param background A 256x192 picture to use instead of the gradient, or nullptr.
void gbaBorder_render(vu16* dst, int frame, const GbaBorderInfo& info, const u16* background);

/// @brief Loads a 256x192 BMP (24 bit, uncompressed) as a border picture.
/// @return Whether it loaded; dst holds 256*192 opaque 15 bit pixels then.
bool gbaBorder_loadBmp(const char* path, u16* dst);
