#pragma once
#include "common.h"

/// @brief What the launcher is doing while it starts, on the bottom screen under the boot page: the
///        step and its name, the numbers it is at, a percentage, a bar, and the time so far (English,
///        in the built-in font, so it needs nothing from the SD card). Drawn by hand into a
///        background layer of the main engine (BG3, which the dialog layers don't use, tiles from 0x1C000, map at 0x7800), which the
///        boot page's hand-over to the browser switches off with the rest of the backgrounds.
class BootStatus
{
public:
    /// @brief Gets the layer ready. Call once the boot page is on screen.
    static void Begin();

    /// @brief Draws a state into memory (a few milliseconds of work); Flush puts it on the screen.
    /// @param stepNo Which step this is (from 1) of stepCount.
    /// @param detail The numbers it is at ("412 / 835 KB"), or empty.
    /// @param percent The whole start-up, 0 to 100.
    static void Show(int stepNo, int stepCount, const char* name, const char* detail, int percent);

    /// @brief Copies what Show drew to the screen's memory. Call it just after a vblank started, so
    ///        no frame is shown half changed.
    static void Flush();

    /// @brief Takes the layer off the screen.
    static void End();

    /// @brief Milliseconds since the program started (counted in vblanks, so about).
    static u32 ElapsedMs();
};
