#pragma once
#include "common.h"

/// @brief The time of day for the clock on the top screen. The real-time clock sits on
///        the ARM7, so reading it means waiting for an answer; Poll() asks, and picks the
///        answer up on a later frame, so a frame never waits.
class Clock
{
public:
    struct Now
    {
        u16 year;   // 2000 to 2099
        u8 month;   // 1 to 12
        u8 day;     // 1 to 31
        u8 weekDay; // 0 is Sunday, worked out from the date (the RTC's own counter is arbitrary)
        u8 hour;    // 0 to 23
        u8 minute;
        u8 second;
    };

    /// @brief Call once a frame from the main thread: asks for the time twice a second
    ///        and collects the answer when it is in.
    static void Poll();

    /// @brief Copies the latest reading. Returns false until the first one is in.
    static bool Get(Now& now);

    /// @brief Changes every time a new reading comes in.
    static u32 GetVersion() { return sVersion; }

    /// @brief Day of the week for a date, 0 being Sunday.
    static u8 WeekDayOf(int year, int month, int day);

    /// @brief Days in a month.
    static int DaysInMonth(int year, int month);

private:
    static inline volatile u32 sVersion = 0;

};
