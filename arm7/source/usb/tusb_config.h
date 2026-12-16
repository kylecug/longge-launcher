// TinyUSB configuration of the Longge DS USB mode (after dspico-usb-examples,
// zlib, LNH team): a mass storage device for the DSpico's microSD card and a
// CDC serial port for the debug monitor.
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#define CFG_TUSB_MCU                OPT_MCU_NONE
#define CFG_TUSB_OS                 OPT_OS_CUSTOM
#define CFG_TUSB_DEBUG              0
#define TUP_DCD_ENDPOINT_MAX        16

#define CFG_TUD_ENABLED             1
#define CFG_TUD_MAX_SPEED           OPT_MODE_FULL_SPEED
#define CFG_TUSB_MEM_SECTION
#define CFG_TUSB_MEM_ALIGN          __attribute__ ((aligned(4)))
#define CFG_TUD_ENDPOINT0_SIZE      64

#define CFG_TUD_CDC                 1
#define CFG_TUD_MSC                 1
#define CFG_TUD_HID                 0
#define CFG_TUD_MIDI                0
#define CFG_TUD_AUDIO               0
#define CFG_TUD_VENDOR              0

#define CFG_TUD_CDC_RX_BUFSIZE      512
#define CFG_TUD_CDC_TX_BUFSIZE      2048
#define CFG_TUD_CDC_EP_BUFSIZE      64
#define CFG_TUD_MSC_EP_BUFSIZE      4096

#ifdef __cplusplus
}
#endif
