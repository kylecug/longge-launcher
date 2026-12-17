#pragma once
#include <libtwl/rtos/rtosEvent.h>

/// @brief Helper class for waiting for vblank.
class VBlank
{
public:
    static void Init()
    {
        rtos_createEvent(&sEvent);
    }

    static void Wait(bool waitNew = true, bool clearAfter = true)
    {
        rtos_waitEvent(&sEvent, waitNew, clearAfter);
    }

    static void NotifyIrq()
    {
        sFrames = sFrames + 1;
        rtos_signalEvent(&sEvent);
    }

    /// @brief The vblanks since the start, for timing what takes a while (about 60 a second).
    static u32 GetFrames() { return sFrames; }

private:
    static rtos_event_t sEvent;
    static volatile u32 sFrames;
};