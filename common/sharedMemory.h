#pragma once

#define SHARED_KEY_XY           (*(vu16*)0x02FFFFA8)
#define SHARED_TOUCH_X          (*(vu16*)0x02FFFFAA)
#define SHARED_TOUCH_Y          (*(vu16*)0x02FFFFAC)

/// The USB mode's state, from the ARM7: USB_STATE_* in the low byte, a count
/// of monitor commands in the high byte.
#define SHARED_USB_STATE        (*(vu16*)0x02FFFFAE)
#define USB_STATE_STARTED       (1 << 0)
#define USB_STATE_MOUNTED       (1 << 1)
#define USB_STATE_MONITOR       (1 << 2)
/// Bits 3 to 7: what the DSpico said (DSPICO_DIAG_* in arm7/source/usb/DSPicoUsb.h)
#define USB_STATE_IRQ           (1 << 3)
#define USB_STATE_EVENT         (1 << 4)
#define USB_STATE_RESET         (1 << 5)
#define USB_STATE_SETUP         (1 << 6)
#define USB_STATE_NO_ANSWER     (1 << 7)
