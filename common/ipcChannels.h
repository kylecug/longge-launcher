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
// Or this bit with bit 0 (top) and bit 1 (bottom): which backlights are on.
#define IPC_PMIC_SCREENS    (1 << 6)

// On IPC_CHANNEL_GBA the ARM9 asks for the switch to GBA mode, once it has
// drawn the border and set which screen the picture goes to. The ARM7 lights
// only that screen and boots the cart in the GBA slot. DS and DS Lite only.
#define IPC_CHANNEL_GBA     22
#define IPC_GBA_SWITCH      (1 << 0)
/// With IPC_GBA_SWITCH: the GBA picture goes to the bottom screen.
#define IPC_GBA_BOTTOM      (1 << 2)
// Longge DS additions: ask for the battery, set the DS Lite backlight with the
// switch, power off, or start the DSpico USB mode. The battery answer comes back
// on IPC_CHANNEL_GBA as IPC_GBA_BATTERY_REPLY (plus IPC_GBA_BATTERY_LOW).
#define IPC_GBA_ASK_BATTERY     (1 << 1)
/// With IPC_GBA_SWITCH: set the DS Lite backlight level in bits 4 and 5 first.
#define IPC_GBA_LEVEL_SET       (1 << 3)
#define IPC_GBA_LEVEL_SHIFT     4
#define IPC_GBA_BATTERY_REPLY   (1 << 8)
#define IPC_GBA_BATTERY_LOW     (1 << 9)
/// Power off at once (nothing to go back to).
#define IPC_GBA_POWER_OFF       (1 << 10)
/// Start the DSpico USB mode (drive + debug monitor). The ARM9 must have
/// handed the GBA slot to the ARM7 and stopped using the SD card.
#define IPC_GBA_USB_START       (1 << 11)

/// The address of the ARM9 usb_diag_t (common/usbDiag.h), as (address & 0x3FFFFF) >> 2.
#define IPC_CHANNEL_USB_DIAG    24

// On IPC_CHANNEL_BATTERY the ARM9 asks (any value) and the ARM7 answers with
// IPC_BATTERY_VALID and a level of 0..15 in the low bits: on a DSi the MCU's
// own level (0, 1, 3, 7 or 15) with IPC_BATTERY_HAS_LEVELS, and the charging
// bit; on a DS or DS Lite only the PMIC's low flag, as 1 (low) or 15.
#define IPC_CHANNEL_BATTERY     23
#define IPC_BATTERY_LEVEL_MASK  0xF
#define IPC_BATTERY_CHARGING    (1 << 4)
#define IPC_BATTERY_HAS_LEVELS  (1 << 5)
#define IPC_BATTERY_VALID       (1 << 8)
