#pragma once
#include <nds/ndstypes.h>

/// @brief What the ARM7 saw in USB mode, in main RAM the ARM9 owns: it sends
///        the address on IPC_CHANNEL_USB_DIAG before IPC_GBA_USB_START, and
///        invalidates its cache before each look.
typedef struct alignas(32)
{
    u32 irqs;       // card interrupts
    u32 polls;      // GET_EVENT reads
    u32 events;     // events other than "none"
    u32 lastEvent;  // the last GET_EVENT word other than 0
    u32 commands;   // USB sub-commands sent (E8)
    u32 sdBlocks;   // the SD card's size in blocks, as found at the start
    u32 sdChecks;   // sector 0 reads while waiting for the PC
    u16 sdFooter;   // the last one's 0x1FE halfword (0xAA55 when the card answers)
    u16 reserved;
} usb_diag_t;
