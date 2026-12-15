#pragma once

/// @brief On a DSi (with SCFG open), runs the ARM9 at 133MHz and remembers how it was.
///        Does nothing on a DS.
void dsiClock_boost();

/// @brief Puts the ARM9 clock back the way dsiClock_boost found it.
void dsiClock_restore();

/// @brief Whether dsiClock_boost took the ARM9 to 133MHz.
bool dsiClock_isBoosted();
