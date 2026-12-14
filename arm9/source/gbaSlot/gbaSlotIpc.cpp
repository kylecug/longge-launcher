#include "common.h"
#include <libtwl/ipc/ipcFifoSystem.h>
#include "ipcChannels.h"
#include "gbaSlotIpc.h"
#include <string.h>
#include <nds/arm9/cache.h>

static volatile s8 sBatteryLow = -1;

static void ipcMessageHandler(u32 channel, u32 data, void* arg)
{
    if (data & IPC_GBA_BATTERY_REPLY)
        sBatteryLow = (data & IPC_GBA_BATTERY_LOW) ? 1 : 0;
}

void gbaIpc_init()
{
    sBatteryLow = -1;
    ipc_setChannelHandler(IPC_CHANNEL_GBA, ipcMessageHandler, nullptr);
    ipc_sendFifoMessage(IPC_CHANNEL_GBA, IPC_GBA_ASK_BATTERY);
}

int gbaIpc_getBatteryLow()
{
    return sBatteryLow;
}

void gbaIpc_powerOff()
{
    ipc_sendFifoMessage(IPC_CHANNEL_GBA, IPC_GBA_POWER_OFF);
}

void gbaIpc_switchToGbaMode(bool bottom, int level)
{
    u32 message = IPC_GBA_SWITCH | (bottom ? IPC_GBA_BOTTOM : 0);
    if (level >= 0)
        message |= IPC_GBA_LEVEL_SET | ((level & 3) << IPC_GBA_LEVEL_SHIFT);
    ipc_sendFifoMessage(IPC_CHANNEL_GBA, message);
}

void gbaIpc_startUsb(usb_diag_t* diag)
{
    memset(diag, 0, sizeof(usb_diag_t));
    DC_FlushRange(diag, sizeof(usb_diag_t));
    ipc_sendFifoMessage(IPC_CHANNEL_USB_DIAG, ((u32)diag & 0x3FFFFF) >> 2);
    ipc_sendFifoMessage(IPC_CHANNEL_GBA, IPC_GBA_USB_START);
}
