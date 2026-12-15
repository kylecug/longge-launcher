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

// On IPC_CHANNEL_BATTERY the ARM9 asks (any value) and the ARM7 answers with
// IPC_BATTERY_VALID and a level of 0..15 in the low bits: on a DSi the MCU's
// own level (0, 1, 3, 7 or 15) with IPC_BATTERY_HAS_LEVELS, and the charging
// bit; on a DS or DS Lite only the PMIC's low flag, as 1 (low) or 15.
#define IPC_CHANNEL_BATTERY     23
#define IPC_BATTERY_LEVEL_MASK  0xF
#define IPC_BATTERY_CHARGING    (1 << 4)
#define IPC_BATTERY_HAS_LEVELS  (1 << 5)
#define IPC_BATTERY_VALID       (1 << 8)
