// USB descriptors of the Longge DS USB mode, after the mass-storage example of
// dspico-usb-examples (zlib, LNH team), itself after the TinyUSB examples (MIT).
#include <string.h>
#include "tusb.h"

enum
{
    ITF_NUM_CDC = 0,
    ITF_NUM_CDC_DATA,
    ITF_NUM_MSC,
    ITF_NUM_TOTAL
};

#define EPNUM_CDC_NOTIF   0x81
#define EPNUM_CDC_OUT     0x02
#define EPNUM_CDC_IN      0x82
#define EPNUM_MSC_OUT     0x03
#define EPNUM_MSC_IN      0x83

static const tusb_desc_device_t sDeviceDescriptor =
{
    .bLength            = sizeof(tusb_desc_device_t),
    .bDescriptorType    = TUSB_DESC_DEVICE,
    .bcdUSB             = 0x0200,
    // an interface association for the CDC pair
    .bDeviceClass       = TUSB_CLASS_MISC,
    .bDeviceSubClass    = MISC_SUBCLASS_COMMON,
    .bDeviceProtocol    = MISC_PROTOCOL_IAD,
    .bMaxPacketSize0    = CFG_TUD_ENDPOINT0_SIZE,
    // TinyUSB's test vendor id; the product id says CDC + MSC as its examples do
    .idVendor           = 0xCAFE,
    .idProduct          = 0x4C03,
    .bcdDevice          = 0x0100,
    .iManufacturer      = 1,
    .iProduct           = 2,
    .iSerialNumber      = 3,
    .bNumConfigurations = 1
};

const uint8_t* tud_descriptor_device_cb(void)
{
    return (const uint8_t*)&sDeviceDescriptor;
}

#define CONFIG_TOTAL_LEN    (TUD_CONFIG_DESC_LEN + TUD_CDC_DESC_LEN + TUD_MSC_DESC_LEN)

static const uint8_t sConfigurationDescriptor[] =
{
    TUD_CONFIG_DESCRIPTOR(1, ITF_NUM_TOTAL, 0, CONFIG_TOTAL_LEN, 0x00, 100),
    TUD_CDC_DESCRIPTOR(ITF_NUM_CDC, 4, EPNUM_CDC_NOTIF, 8, EPNUM_CDC_OUT, EPNUM_CDC_IN, 64),
    TUD_MSC_DESCRIPTOR(ITF_NUM_MSC, 5, EPNUM_MSC_OUT, EPNUM_MSC_IN, 64),
};

const uint8_t* tud_descriptor_configuration_cb(uint8_t index)
{
    (void)index;
    return sConfigurationDescriptor;
}

static const char* const sStrings[] =
{
    NULL,               // 0: language, below
    "Longge",           // 1: manufacturer
    "Longge DS",        // 2: product
    "LONGGE-DS-0001",   // 3: serial
    "Longge DS debug",  // 4: CDC interface
    "Longge DS SD",     // 5: MSC interface
};

static uint16_t sStringBuffer[32 + 1];

const uint16_t* tud_descriptor_string_cb(uint8_t index, uint16_t langid)
{
    (void)langid;
    size_t count;
    if (index == 0)
    {
        sStringBuffer[1] = 0x0409; // English (US)
        count = 1;
    }
    else
    {
        if (index >= sizeof(sStrings) / sizeof(sStrings[0]))
            return NULL;
        const char* text = sStrings[index];
        count = strlen(text);
        if (count > 32)
            count = 32;
        for (size_t i = 0; i < count; i++)
            sStringBuffer[1 + i] = text[i];
    }
    sStringBuffer[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2 * count + 2));
    return sStringBuffer;
}
