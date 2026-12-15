#pragma once
#include "gui/font/nitroFont2.h"

/// @brief What is in the GBA slot.
struct GbaCartInfo
{
    bool present = false;
    /// @brief The header's title, trimmed ASCII.
    char title[13] = "";
    char gameCode[5] = "";
};

/// @brief Whether this console can boot a GBA cart at all: a DS or DS Lite,
///        not a DSi or 3DS, which have no GBA slot.
bool gbaBoot_isSupported();

/// @brief Looks at the GBA slot. Reads the header only, so it is quick and safe
///        to call whenever the settings sheet opens.
GbaCartInfo gbaBoot_detect();

/// @brief What the border around the GBA picture shows.
struct GbaBootBorder
{
    const nft2_header_t* font = nullptr;
    /// @brief The launcher's accent colour as 8 bit RGB.
    u8 accentR = 0x40, accentG = 0x80, accentB = 0xE0;
    const char* title = "";
};

/// @brief Fades out, draws the border, sends the GBA picture to the chosen
///        screen and asks the ARM7 to switch the console to GBA mode. Does not
///        return. A picture at /_pico/gbaborder.bmp (256x192, 24 bit) replaces
///        the drawn border.
[[noreturn]] void gbaBoot_start(bool bottomScreen, const GbaBootBorder& border);
