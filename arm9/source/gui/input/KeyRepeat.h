#pragma once
#include "common.h"

/// @brief SuperFW's key repeat (src/menu.c: KEY_REPEAT_INITIAL, _MID, _FAST, _CNT1), used by every screen of the launcher
///        that repeats the directions, so a held key scrolls at the same speed everywhere:
///        384 ms before the first repeat, then 160 ms for the next six, then 96 ms.
///        Time is kept in thirds of a millisecond so a frame of 60 Hz is 50 of them (SuperFW counts 50/3 ms a frame).
namespace KeyRepeat
{
    constexpr u32 kInitial = 384 * 3;
    constexpr u32 kMid = 160 * 3;
    constexpr u32 kFast = 96 * 3;
    constexpr u32 kMidRepeats = 5;
    /// @brief Thirds of a millisecond in one frame at 60 Hz.
    constexpr u32 kFrame60 = 50;

    struct Timer
    {
        u32 wait = 0;
        u32 count = 0;

        /// @brief The key went down.
        void Press()
        {
            wait = kInitial;
            count = 0;
        }

        /// @brief The key is still down after elapsed (thirds of a millisecond): true when a repeat is due.
        bool Tick(u32 elapsed)
        {
            if (elapsed < wait)
            {
                wait -= elapsed;
                return false;
            }
            if (count > kMidRepeats)
            {
                wait = kFast;
            }
            else
            {
                wait = kMid;
                count++;
            }
            return true;
        }
    };
}
