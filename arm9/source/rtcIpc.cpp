#include "common.h"
#include <string.h>
#include <nds/arm9/cache.h>
#include <libtwl/rtos/rtosEvent.h>
#include <libtwl/rtos/rtosMutex.h>
#include <libtwl/ipc/ipcFifoSystem.h>
#include "ipcChannels.h"
#include "rtcIpc.h"
#include <libtwl/rtos/rtosIrq.h>

static rtos_mutex_t sMutex;
static rtos_event_t sEvent;

alignas(32) static union
{
    rtc_datetime_t dateTime;
    u8 sizeAlign[32]; // ensure the size is also cache aligned to not corrupt nearby memory when invalidating
} sDateTime;

static void ipcMessageHandler(u32 channel, u32 data, void* arg)
{
    rtos_signalEvent(&sEvent);
}

void rtc_init()
{
    rtos_createMutex(&sMutex);
    rtos_createEvent(&sEvent);
    ipc_setChannelHandler(IPC_CHANNEL_RTC, ipcMessageHandler, nullptr);
}

// An asynchronous read keeps the mutex from its request until it is collected, so
// sDateTime and the event are its own meanwhile. See rtc_requestDateTimeAsync.
static bool sAsyncPending = false;
static bool sAsyncReady = false;
static rtc_datetime_t sAsyncResult;

// with the mutex held by the asynchronous read's thread
static void finishAsync()
{
    rtos_waitEvent(&sEvent, false, true);
    memcpy(&sAsyncResult, &sDateTime.dateTime, sizeof(rtc_datetime_t));
    sAsyncPending = false;
    sAsyncReady = true;
    rtos_unlockMutex(&sMutex);
}

bool rtc_requestDateTimeAsync()
{
    if (sAsyncPending || sAsyncReady)
        return true;
    if (!rtos_tryLockMutex(&sMutex))
        return false;
    rtos_clearEvent(&sEvent);
    DC_InvalidateRange(&sDateTime, sizeof(sDateTime));
    sAsyncPending = true;
    ipc_sendFifoMessage(IPC_CHANNEL_RTC, (u32)&sDateTime >> 2);
    return true;
}

bool rtc_pollDateTimeAsync(rtc_datetime_t* dateTime)
{
    if (sAsyncPending)
    {
        u32 irq = rtos_disableIrqs();
        bool answered = sEvent.flag;
        rtos_restoreIrqs(irq);
        if (!answered)
            return false;
        finishAsync();
    }
    if (!sAsyncReady)
        return false;
    memcpy(dateTime, &sAsyncResult, sizeof(rtc_datetime_t));
    sAsyncReady = false;
    return true;
}

void rtc_readDateTime(rtc_datetime_t* dateTime)
{
    rtos_lockMutex(&sMutex);
    {
        // the same thread may still have an asynchronous read out: collect it first
        // (finishAsync gives back the lock that read took; this call keeps its own)
        if (sAsyncPending)
            finishAsync();
        rtos_clearEvent(&sEvent);
        DC_InvalidateRange(&sDateTime, sizeof(sDateTime));
        ipc_sendFifoMessage(IPC_CHANNEL_RTC, (u32)&sDateTime >> 2);
        rtos_waitEvent(&sEvent, false, true);
        memcpy(dateTime, &sDateTime.dateTime, sizeof(rtc_datetime_t));
    }
    rtos_unlockMutex(&sMutex);
}
