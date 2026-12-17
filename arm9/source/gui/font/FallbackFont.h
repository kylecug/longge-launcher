#pragma once

/// @brief Loads the CJK fallback font from the SD card and registers it with
///        \see nft2_setFallbackFont, so Chinese file names and game titles
///        can be drawn although the built-in fonts have no such glyphs.
///        The font is optional: without the file everything looks as before.
/// @param path The path of the .nft2 font file.
/// @return True if the font was loaded, or false otherwise.
bool fallbackFont_load(const char* path);

/// @brief True once fallbackFont_load has loaded the font, so Chinese text can be drawn.
bool fallbackFont_isLoaded();

/// @brief Loads /_pico/fonts/<px>px.nft2 in place of the font loaded now (Fusion Pixel at that
///        pixel size). Any size there can be picked: the screens measure the font. Without the
///        file, the 12 px font, then the old cjk.nft2, are tried.
/// @return The pixel size loaded, or 0 when none could be.
int fallbackFont_loadSize(int px);

/// @brief The same, in steps, so the work can be spread over frames and shown as it goes (the boot).
///        Begin opens the file and gives the bytes to read; LoadStep reads up to \p bytes more.
/// @return Begin: false when there is nothing to step through (the size is loaded already, or
///         there is no file for it): call fallbackFont_loadSize then.
bool fallbackFont_beginLoadSize(int px, u32& total);

/// @return 0 while there is more to read, 1 when the font is loaded, -1 when it failed (the file
///         is closed): call fallbackFont_loadSize then, which tries the other files.
int fallbackFont_loadStep(u32 bytes, u32& done);

/// @brief The pixel size of the font loaded, 0 for none or one loaded by path.
int fallbackFont_getSize();

/// @brief The pixel sizes there are fonts for in /_pico/fonts, smallest first.
int fallbackFont_listSizes(int* sizes, int max);
