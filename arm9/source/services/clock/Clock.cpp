#include "common.h"
#include <algorithm>
#include "rtcIpc.h"
#include "Clock.h"

// a reading twice a second keeps the minute turning over on time
#define CLOCK_READ_INTERVAL_FRAMES  30

static Clock::Now sNow;
static u32 sFramesSinceRequest = CLOCK_READ_INTERVAL_FRAMES;
static bool sRequested = false;

static u8 fromBcd(u8 value)
{
    return (value >> 4) * 10 + (value & 0xF);
}

u8 Clock::WeekDayOf(int year, int month, int day)
{
    // Sakamoto's method
    static const u8 kOffsets[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    if (month < 3)
        year--;
    return (year + year / 4 - year / 100 + year / 400 + kOffsets[month - 1] + day) % 7;
}

int Clock::DaysInMonth(int year, int month)
{
    static const u8 kDays[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (month == 2 && ((year % 4 == 0 && year % 100 != 0) || year % 400 == 0))
        return 29;
    return kDays[(month - 1) % 12];
}

void Clock::Poll()
{
    if (sRequested)
    {
        rtc_datetime_t dateTime;
        if (!rtc_pollDateTimeAsync(&dateTime))
            return;
        sRequested = false;
        Now now;
        now.year = 2000 + fromBcd(dateTime.date.year);
        now.month = std::clamp<int>(fromBcd(dateTime.date.month), 1, 12);
        now.day = std::clamp<int>(fromBcd(dateTime.date.monthDay), 1, 31);
        // the DS keeps 24 hour time; the bits above the hour are 12 hour time's PM flag
        now.hour = fromBcd(dateTime.time.hour) % 24;
        now.minute = fromBcd(dateTime.time.minute) % 60;
        now.second = fromBcd(dateTime.time.second) % 60;
        now.weekDay = WeekDayOf(now.year, now.month, now.day);
        sNow = now;
        sVersion = sVersion + 1;
    }
    else if (++sFramesSinceRequest >= CLOCK_READ_INTERVAL_FRAMES)
    {
        if (rtc_requestDateTimeAsync())
        {
            sRequested = true;
            sFramesSinceRequest = 0;
        }
    }
}

bool Clock::Get(Now& now)
{
    if (sVersion == 0)
        return false;
    now = sNow;
    return true;
}
