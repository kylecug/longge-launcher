#pragma once

/// @brief The pages of the main screen, switched with L and R.
enum class BrowserPage
{
    /// @brief The games marked as favorites, from every folder of the DS card.
    Favorites,
    /// @brief The DS card, folder by folder.
    NdsSd,
    /// @brief The SD card of the Supercard in the GBA slot ("gba:").
    GbaSd,
    /// @brief The games kept in the Supercard's NOR flash.
    GbaNor,
    Count
};
