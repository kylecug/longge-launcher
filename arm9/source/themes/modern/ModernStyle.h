#pragma once
#include "common.h"

/// @brief The three looks of the modern theme, picked by "style" in theme.json.
enum class ModernStyle : u8
{
    /// @brief Dark, with a tinted bar and an accent stripe on the focused row.
    Night,
    /// @brief Light, with white cards and dark text.
    Mist,
    /// @brief Graphite grey, with an accent ring around the focused row.
    Handheld
};
