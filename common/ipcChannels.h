#pragma once

#define IPC_CHANNEL_DSI_SD  16
#define IPC_CHANNEL_DLDI    17
#define IPC_CHANNEL_LOADER  18
#define IPC_CHANNEL_SOUND   19
#define IPC_CHANNEL_RTC     20
#define IPC_CHANNEL_PMIC    21

// On IPC_CHANNEL_PMIC the ARM9 sends a backlight level (0..3), or this bit
// alone to ask whether the console has levels at all; the ARM7 answers 1 or 0
// on the same channel.
#define IPC_PMIC_ASK_LEVELS (1 << 7)

// On IPC_CHANNEL_GBA the ARM9 asks for the GBA mode switch (it has drawn the
// border and set the screen swap already, and halts after sending) or asks for
// the battery state, which the ARM7 answers on the same channel with
// IPC_GBA_BATTERY_REPLY, plus IPC_GBA_BATTERY_LOW when the PMIC says low.
#define IPC_CHANNEL_GBA     22
/// The address of the ARM9's usb_diag_t (common/usbDiag.h), as (address & 0x3FFFFF) >> 2.
#define IPC_CHANNEL_USB_DIAG 23

#define IPC_GBA_SWITCH          (1 << 0)
#define IPC_GBA_ASK_BATTERY     (1 << 1)
/// With IPC_GBA_SWITCH: the GBA picture goes to the bottom screen.
#define IPC_GBA_BOTTOM          (1 << 2)
/// With IPC_GBA_SWITCH: set the DS Lite backlight level in bits 4 and 5 first.
#define IPC_GBA_LEVEL_SET       (1 << 3)
#define IPC_GBA_LEVEL_SHIFT     4
#define IPC_GBA_BATTERY_REPLY   (1 << 8)
#define IPC_GBA_BATTERY_LOW     (1 << 9)
/// The stand-alone Longge DS app has nothing to go back to: its Back powers off.
#define IPC_GBA_POWER_OFF       (1 << 10)
/// Start the DSpico USB mode (drive + debug monitor). The ARM9 must have
/// handed the GBA slot to the ARM7 and stopped using the SD card.
#define IPC_GBA_USB_START       (1 << 11)
