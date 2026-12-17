#pragma once
#include "themes/material/MaterialColorScheme.h"

namespace classic
{
    /// @brief Puts the classic theme's colours into a Material colour scheme, so what is still
    ///        drawn the old way (the top screen, the remaining sheets) matches the classic screen.
    void ApplyToScheme(MaterialColorScheme& scheme);
}
