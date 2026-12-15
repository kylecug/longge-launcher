#pragma once
#include "common.h"

/// @brief The keys held when the launcher started, taken once at the top of main, so a
///        key held while switching on can change how this run starts (SELECT leaves the
///        75 Hz test off, B skips auto start).
class BootKeys
{
public:
    /// @brief Bits as KEYINPUT's, 1 for a held key: bit 0 A, bit 1 B, bit 2 SELECT.
    static inline u16 sHeld = 0;

    static void Capture()
    {
        sHeld = ~(*(vu16*)0x04000130) & 0x3FF;
    }

    static bool IsHeld(u16 mask) { return (sHeld & mask) != 0; }
    /// @brief B, right now.
    static bool IsBHeldNow() { return !(*(vu16*)0x04000130 & (1 << 1)); }
};
