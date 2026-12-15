#include "common.h"
#include <libtwl/ipc/ipcFifoSystem.h>
#include "ipcChannels.h"
#include "backlightIpc.h"

/// @brief -1 until the ARM7 answers, then 1 or 0.
static volatile s8 sHasLevels = -1;

static void ipcMessageHandler(u32 channel, u32 data, void* arg)
{
    sHasLevels = data != 0 ? 1 : 0;
}

void backlight_init()
{
    ipc_setChannelHandler(IPC_CHANNEL_PMIC, ipcMessageHandler, nullptr);
    ipc_sendFifoMessage(IPC_CHANNEL_PMIC, IPC_PMIC_ASK_LEVELS);
}

bool backlight_hasLevels()
{
    return sHasLevels != 0;
}

void backlight_setLevel(unsigned int level)
{
    ipc_sendFifoMessage(IPC_CHANNEL_PMIC, level & 3);
}

void backlight_setScreens(bool top, bool bottom)
{
    ipc_sendFifoMessage(IPC_CHANNEL_PMIC, IPC_PMIC_SCREENS | (top ? 1 : 0) | (bottom ? 2 : 0));
}

static volatile u32 sBatteryReply = 0;

static void batteryMessageHandler(u32 channel, u32 data, void* arg)
{
    sBatteryReply = data;
}

void battery_request()
{
    static bool sHandlerSet = false;
    if (!sHandlerSet)
    {
        ipc_setChannelHandler(IPC_CHANNEL_BATTERY, batteryMessageHandler, nullptr);
        sHandlerSet = true;
    }
    ipc_sendFifoMessage(IPC_CHANNEL_BATTERY, 1);
}

BatteryState battery_get()
{
    BatteryState state;
    u32 reply = sBatteryReply;
    if (!(reply & IPC_BATTERY_VALID))
        return state;
    state.valid = true;
    state.level = reply & IPC_BATTERY_LEVEL_MASK;
    state.charging = (reply & IPC_BATTERY_CHARGING) != 0;
    state.hasLevels = (reply & IPC_BATTERY_HAS_LEVELS) != 0;
    return state;
}
