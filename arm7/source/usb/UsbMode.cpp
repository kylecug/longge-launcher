// The Longge DS USB mode: the DSpico's microSD card as a USB drive, and a serial
// port with a small monitor that reads and writes the GBA slot for a program on
// the PC. The drive part follows the mass-storage example of dspico-usb-examples
// (zlib, LNH team).
#include "common.h"
#include <string.h>
#include <nds/disc_io.h>
#include <libtwl/rtos/rtosThread.h>
#include <libtwl/rtos/rtosEvent.h>
#include <libtwl/spi/spiPmic.h>
#include "tusb.h"
#include "sharedMemory.h"
#include "UsbMode.h"
#include "DSPicoUsb.h"
#include "usbDiag.h"

usb_diag_t* gUsbDiag;
static u8 sCheckBuffer[512] alignas(4);
static u32 sPollFrames;

extern FN_MEDIUM_READSECTORS _DLDI_readSectors_ptr;
extern FN_MEDIUM_WRITESECTORS _DLDI_writeSectors_ptr;

#define MONITOR_VERSION     "Longge DS USB monitor 1"
#define REG_EXMEMSTAT7      (*(vu16*)0x04000204)
#define SLOT2_START         0x08000000u
#define SLOT2_END           0x0B000000u

static bool sStarted;
static u32 sSdBlockCount;
static u8 sSector0Buffer[512] alignas(4);

static rtos_thread_t sUsbThread;
static u32 sUsbThreadStack[512];
static rtos_thread_t sMonitorThread;
static u32 sMonitorThreadStack[512];
static rtos_event_t sMonitorEvent;
static u8 sCommandCount;

static void setState(u16 flags)
{
    SHARED_USB_STATE = flags | (gDspicoUsbDiag & 0xF8) | (sCommandCount << 8);
}

static void updateState()
{
    u16 flags = USB_STATE_STARTED;
    if (tud_mounted())
        flags |= USB_STATE_MOUNTED;
    if (tud_cdc_connected())
        flags |= USB_STATE_MONITOR;
    setState(flags);
}

// ---------------------------------------------------------------------------
// The drive

// After https://github.com/asiekierka/nrio-usb-disk (msc_find_block_count, Asie),
// as the example does: the DSpico doesn't tell the card's size.
static u32 findSdCardBlockCount()
{
    rtos_lockMutex(&gCardMutex);
    _DLDI_readSectors_ptr(0, 1, sSector0Buffer);
    rtos_unlockMutex(&gCardMutex);

    u16 footer = sSector0Buffer[510] | (sSector0Buffer[511] << 8);
    if (footer != 0xAA55)
        return 0;
    u8 bootOpcode = sSector0Buffer[0];
    if (bootOpcode == 0xEB || bootOpcode == 0xE9 || bootOpcode == 0xE8)
    {
        if (!memcmp(sSector0Buffer + 54, "FAT", 3) || !memcmp(sSector0Buffer + 82, "FAT32   ", 8))
        {
            u32 totalSectors = *(u32*)(sSector0Buffer + 32);
            if (totalSectors < 0x10000)
                totalSectors = sSector0Buffer[19] | (sSector0Buffer[20] << 8);
            return totalSectors;
        }
    }
    u32 blockCount = 0;
    for (u32 entry = 0x1BE; entry < 0x1FE; entry += 16)
    {
        u32 start = *(u16*)(sSector0Buffer + entry + 8) | (*(u16*)(sSector0Buffer + entry + 10) << 16);
        u32 count = *(u16*)(sSector0Buffer + entry + 12) | (*(u16*)(sSector0Buffer + entry + 14) << 16);
        if (start + count > blockCount)
            blockCount = start + count;
    }
    return blockCount;
}

extern "C" void tud_msc_inquiry_cb(uint8_t lun, uint8_t vendor_id[8], uint8_t product_id[16], uint8_t product_rev[4])
{
    (void)lun;
    memcpy(vendor_id, "Longge", 6);
    memcpy(product_id, "DS SD card", 10);
    memcpy(product_rev, "1.0", 3);
}

extern "C" bool tud_msc_test_unit_ready_cb(uint8_t lun)
{
    (void)lun;
    return sSdBlockCount != 0;
}

extern "C" void tud_msc_capacity_cb(uint8_t lun, uint32_t* block_count, uint16_t* block_size)
{
    (void)lun;
    *block_count = sSdBlockCount;
    *block_size = 512;
}

extern "C" bool tud_msc_start_stop_cb(uint8_t lun, uint8_t power_condition, bool start, bool load_eject)
{
    (void)lun;
    (void)power_condition;
    (void)start;
    (void)load_eject;
    return true;
}

extern "C" int32_t tud_msc_read10_cb(uint8_t lun, uint32_t lba, uint32_t offset, void* buffer, uint32_t bufsize)
{
    (void)lun;
    if (offset != 0 || (bufsize % 512) != 0)
        return -1;
    rtos_lockMutex(&gCardMutex);
    _DLDI_readSectors_ptr(lba, bufsize / 512, buffer);
    rtos_unlockMutex(&gCardMutex);
    return (int32_t)bufsize;
}

extern "C" bool tud_msc_is_writable_cb(uint8_t lun)
{
    (void)lun;
    return true;
}

extern "C" int32_t tud_msc_write10_cb(uint8_t lun, uint32_t lba, uint32_t offset, uint8_t* buffer, uint32_t bufsize)
{
    (void)lun;
    if (offset != 0 || (bufsize % 512) != 0)
        return -1;
    rtos_lockMutex(&gCardMutex);
    _DLDI_writeSectors_ptr(lba, bufsize / 512, buffer);
    rtos_unlockMutex(&gCardMutex);
    return (int32_t)bufsize;
}

extern "C" int32_t tud_msc_scsi_cb(uint8_t lun, uint8_t const scsi_cmd[16], void* buffer, uint16_t bufsize)
{
    (void)scsi_cmd;
    (void)buffer;
    (void)bufsize;
    tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x20, 0x00);
    return -1;
}

// ---------------------------------------------------------------------------
// The monitor: one command a line, answers in text ending with "OK" or "ERR ..."

extern "C" void tud_cdc_rx_cb(uint8_t itf)
{
    (void)itf;
    rtos_signalEvent(&sMonitorEvent);
}

extern "C" void tud_cdc_tx_complete_cb(uint8_t itf)
{
    (void)itf;
    rtos_signalEvent(&sMonitorEvent);
}

extern "C" void tud_cdc_line_state_cb(uint8_t itf, bool dtr, bool rts)
{
    (void)itf;
    (void)dtr;
    (void)rts;
    rtos_signalEvent(&sMonitorEvent);
}

static void writeBytes(const void* data, u32 length)
{
    const u8* bytes = (const u8*)data;
    while (length > 0)
    {
        if (!tud_cdc_connected())
            return;
        u32 written = tud_cdc_write(bytes, length);
        bytes += written;
        length -= written;
        if (length > 0)
        {
            tud_cdc_write_flush();
            rtos_waitEvent(&sMonitorEvent, false, true);
        }
    }
}

static void writeText(const char* text)
{
    writeBytes(text, strlen(text));
}

static void writeHex(u32 value, int digits)
{
    char text[9];
    for (int i = 0; i < digits; i++)
    {
        u32 nibble = (value >> ((digits - 1 - i) * 4)) & 15;
        text[i] = nibble < 10 ? '0' + nibble : 'a' + nibble - 10;
    }
    text[digits] = 0;
    writeText(text);
}

static void finish()
{
    tud_cdc_write_flush();
}

static const char* skipSpaces(const char* text)
{
    while (*text == ' ' || *text == '\t')
        text++;
    return text;
}

static bool parseHex(const char*& text, u32& value)
{
    text = skipSpaces(text);
    if (text[0] == '0' && (text[1] == 'x' || text[1] == 'X'))
        text += 2;
    value = 0;
    int digits = 0;
    while (true)
    {
        char c = *text;
        u32 nibble;
        if (c >= '0' && c <= '9')
            nibble = c - '0';
        else if (c >= 'a' && c <= 'f')
            nibble = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F')
            nibble = c - 'A' + 10;
        else
            break;
        value = (value << 4) | nibble;
        digits++;
        text++;
    }
    return digits > 0 && digits <= 8;
}

static bool inSlot2(u32 address, u32 length)
{
    return address >= SLOT2_START && address < SLOT2_END && length <= SLOT2_END - address;
}

static void cmdRead(const char* args, int size)
{
    u32 address, count = 1;
    if (!parseHex(args, address))
        return writeText("ERR address\n");
    const char* rest = args;
    if (!parseHex(rest, count))
        count = 1;
    if (count == 0 || count > 0x1000 || (address & (size - 1)) || !inSlot2(address, count * size))
        return writeText("ERR range\n");
    for (u32 i = 0; i < count; i++)
    {
        u32 value;
        if (size == 1)
            value = *(vu8*)(address + i);
        else if (size == 2)
            value = *(vu16*)(address + i * 2);
        else
            value = *(vu32*)(address + i * 4);
        writeHex(value, size * 2);
        writeText((i % 8) == 7 || i == count - 1 ? "\n" : " ");
    }
    writeText("OK\n");
}

static void cmdWrite(const char* args, int size)
{
    u32 address, value;
    if (!parseHex(args, address) || !parseHex(args, value))
        return writeText("ERR arguments\n");
    if ((address & (size - 1)) || !inSlot2(address, size))
        return writeText("ERR range\n");
    if (size == 1)
        *(vu8*)address = value;
    else if (size == 2)
        *(vu16*)address = value;
    else
        *(vu32*)address = value;
    writeText("OK\n");
}

static void cmdSupercardMode(const char* args)
{
    u32 mode;
    if (!parseHex(args, mode))
        return writeText("ERR mode\n");
    vu16* reg = (vu16*)0x09FFFFFE;
    *reg = 0xA55A;
    *reg = 0xA55A;
    *reg = mode;
    *reg = mode;
    writeText("OK\n");
}

static void cmdExmem(const char* args)
{
    u32 value;
    if (parseHex(args, value))
        REG_EXMEMSTAT7 = (REG_EXMEMSTAT7 & ~0x7F) | (value & 0x7F);
    writeText("exmem ");
    writeHex(REG_EXMEMSTAT7, 4);
    writeText("\nOK\n");
}

static u32 crc32Update(u32 crc, u8 byte)
{
    crc ^= byte;
    for (int bit = 0; bit < 8; bit++)
        crc = (crc >> 1) ^ (0xEDB88320 & -(crc & 1));
    return crc;
}

// "dump" sends LENGTH raw bytes after a "BIN LENGTH" line; "crc" only their CRC-32
static void cmdDump(const char* args, bool crcOnly)
{
    u32 address, length;
    if (!parseHex(args, address) || !parseHex(args, length))
        return writeText("ERR arguments\n");
    if ((address & 1) || (length & 1) || length == 0 || !inSlot2(address, length))
        return writeText("ERR range\n");
    u32 crc = 0xFFFFFFFF;
    if (!crcOnly)
    {
        writeText("BIN ");
        writeHex(length, 8);
        writeText("\n");
    }
    u16 chunk[256];
    for (u32 done = 0; done < length; )
    {
        u32 part = length - done;
        if (part > sizeof(chunk))
            part = sizeof(chunk);
        for (u32 i = 0; i < part / 2; i++)
            chunk[i] = *(vu16*)(address + done + i * 2);
        if (crcOnly)
        {
            const u8* bytes = (const u8*)chunk;
            for (u32 i = 0; i < part; i++)
                crc = crc32Update(crc, bytes[i]);
        }
        else
        {
            writeBytes(chunk, part);
        }
        done += part;
    }
    if (crcOnly)
    {
        writeText("crc ");
        writeHex(~crc, 8);
        writeText("\n");
    }
    writeText("OK\n");
}

static void runCommand(char* line)
{
    sCommandCount++;
    updateState();
    char* args = line;
    while (*args && *args != ' ')
        args++;
    if (*args)
        *args++ = 0;

    if (!strcmp(line, "help"))
    {
        writeText(
            "r8|r16|r32 ADDR [COUNT]   read the GBA slot (hex)\n"
            "w8|w16|w32 ADDR VALUE     write the GBA slot\n"
            "sc MODE                   Supercard mode register (a55a a55a MODE MODE)\n"
            "ex [VALUE]                ARM7 EXMEMSTAT bits 0-6 (slot timing, PHI)\n"
            "dump ADDR LEN             raw bytes after a BIN line\n"
            "crc ADDR LEN              CRC-32 of the bytes\n"
            "info | poweroff\n"
            "OK\n");
    }
    else if (!strcmp(line, "info"))
    {
        writeText(MONITOR_VERSION "\nexmem ");
        writeHex(REG_EXMEMSTAT7, 4);
        writeText("\nsd blocks ");
        writeHex(sSdBlockCount, 8);
        writeText("\nOK\n");
    }
    else if (!strcmp(line, "r8"))
        cmdRead(args, 1);
    else if (!strcmp(line, "r16"))
        cmdRead(args, 2);
    else if (!strcmp(line, "r32"))
        cmdRead(args, 4);
    else if (!strcmp(line, "w8"))
        cmdWrite(args, 1);
    else if (!strcmp(line, "w16"))
        cmdWrite(args, 2);
    else if (!strcmp(line, "w32"))
        cmdWrite(args, 4);
    else if (!strcmp(line, "sc"))
        cmdSupercardMode(args);
    else if (!strcmp(line, "ex"))
        cmdExmem(args);
    else if (!strcmp(line, "dump"))
        cmdDump(args, false);
    else if (!strcmp(line, "crc"))
        cmdDump(args, true);
    else if (!strcmp(line, "poweroff"))
    {
        writeText("OK\n");
        finish();
        pmic_shutdown();
    }
    else if (line[0] != 0)
        writeText("ERR unknown command, try help\n");
    finish();
}

static void monitorThreadMain(void* arg)
{
    (void)arg;
    char line[128];
    u32 length = 0;
    while (true)
    {
        rtos_waitEvent(&sMonitorEvent, false, true);
        updateState();
        while (tud_cdc_available())
        {
            char c;
            if (tud_cdc_read(&c, 1) != 1)
                break;
            if (c == '\r')
                continue;
            if (c == '\n')
            {
                line[length] = 0;
                runCommand(line);
                length = 0;
            }
            else if (length < sizeof(line) - 1)
            {
                line[length++] = c;
            }
        }
    }
}

// ---------------------------------------------------------------------------

static void usbThreadMain(void* arg)
{
    (void)arg;
    while (true)
        tud_task();
}

extern "C" void tud_mount_cb(void)
{
    rtos_signalEvent(&sMonitorEvent);
}

extern "C" void tud_umount_cb(void)
{
    rtos_signalEvent(&sMonitorEvent);
}

void usbMode_poll()
{
    if (!sStarted)
        return;
    dcd_dspico_poll();
    updateState();

    // once a second while no PC is there: does the card still answer at all?
    if (gUsbDiag && !tud_mounted() && (++sPollFrames % 60) == 0)
    {
        rtos_lockMutex(&gCardMutex);
        _DLDI_readSectors_ptr(0, 1, sCheckBuffer);
        rtos_unlockMutex(&gCardMutex);
        gUsbDiag->sdFooter = sCheckBuffer[510] | (sCheckBuffer[511] << 8);
        gUsbDiag->sdChecks++;
    }
}

void usbMode_setDiag(u32 data)
{
    gUsbDiag = (usb_diag_t*)(0x02000000 | (data << 2));
}

void usbMode_start()
{
    if (sStarted)
        return;
    sStarted = true;
    setState(USB_STATE_STARTED);

    // slow, safe GBA slot timings to begin with (the monitor's "ex" changes them)
    REG_EXMEMSTAT7 = (REG_EXMEMSTAT7 & ~0x7F) | 0x03;

    sSdBlockCount = findSdCardBlockCount();
    if (gUsbDiag)
        gUsbDiag->sdBlocks = sSdBlockCount;

    rtos_createEvent(&sMonitorEvent);
    tusb_rhport_init_t init =
    {
        .role = TUSB_ROLE_DEVICE,
        .speed = TUSB_SPEED_AUTO
    };
    tusb_init(0, &init);

    rtos_createThread(&sUsbThread, 3, usbThreadMain, nullptr, sUsbThreadStack, sizeof(sUsbThreadStack));
    rtos_wakeupThread(&sUsbThread);
    rtos_createThread(&sMonitorThread, 5, monitorThreadMain, nullptr, sMonitorThreadStack, sizeof(sMonitorThreadStack));
    rtos_wakeupThread(&sMonitorThread);
}
