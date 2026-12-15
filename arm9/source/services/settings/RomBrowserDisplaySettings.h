#pragma once
#include "RomBrowserLayout.h"
#include "RomBrowserSortMode.h"

class RomBrowserDisplaySettings
{
public:
    RomBrowserLayout layout = RomBrowserLayout::HorizontalIconGrid;
    RomBrowserSortMode sortMode = RomBrowserSortMode::NameAscending;
    bool hideEmptyFolders = false;
    /// @brief Draws the list and grid layouts of the built-in themes with
    ///        sprites and a tiled background instead of the 3D engine, which
    ///        lets the faster refresh rates run (see FrameRate and Render2D).
    bool list2D = false;
};
