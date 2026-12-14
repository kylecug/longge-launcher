#pragma once

/// @brief Starts the DSpico USB port: a drive for the microSD card and a
///        serial port with the debug monitor (see docs/usb-mode.md). The ARM9
///        must not use the SD card from then on, and must have handed the GBA
///        slot to the ARM7. There is no way back but powering off.
void usbMode_start();

/// @brief Once a frame: asks the DSpico for USB events whether or not its
///        interrupt came, and updates the state the ARM9 shows.
void usbMode_poll();

/// @brief Where the ARM9's usb_diag_t is (IPC_CHANNEL_USB_DIAG data).
void usbMode_setDiag(u32 data);
