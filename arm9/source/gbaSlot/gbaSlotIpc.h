#pragma once
#include "usbDiag.h"

/// @brief Registers the reply handler of IPC_CHANNEL_GBA and asks the ARM7 for
///        the battery state.
void gbaIpc_init();

/// @brief -1 until the ARM7 answered, then 1 when the battery is low, else 0.
int gbaIpc_getBatteryLow();

/// @brief Asks the ARM7 to switch the console to GBA mode. The screen swap and
///        the border must be set up already; the ARM9 should halt after this.
/// @param bottom Whether the GBA picture goes to the bottom screen.
/// @param level DS Lite backlight level 0..3, or -1 to leave it as it is.
void gbaIpc_switchToGbaMode(bool bottom, int level);

/// @brief Powers the console off (the stand-alone app's Back).
void gbaIpc_powerOff();

/// @brief Starts the DSpico USB mode on the ARM7. Hand the GBA slot to the
///        ARM7 first, and touch the SD card no more.
void gbaIpc_startUsb(usb_diag_t* diag);
