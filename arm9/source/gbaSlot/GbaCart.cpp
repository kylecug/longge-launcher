#include "common.h"
#include <string.h>
#include "GbaCart.h"

#define REG_EXMEMCNT_GBA    (*(vu16*)0x04000204)
#define GBA_ROM             ((vu16*)0x08000000)
#define SC_MODE_REG         (*(vu16*)0x09FFFFFE)
#define SC_MODE_MAGIC       0xA55A
// Supercard mode bits: 1 SDRAM mapped (else flash), 2 SD interface, 4 writable
#define SC_MODE_FLASH       0x0
#define SC_MODE_SDRAM_RW    0x5

// Where SuperFW keeps its name, as in its rom_boot.S and the rescue loader
#define SUPERFW_NAME_OFFSET 0xF0
#define LONGGE_VER_OFFSET   0xD8

static void setSupercardMode(u16 mode)
{
    SC_MODE_REG = SC_MODE_MAGIC;
    SC_MODE_REG = SC_MODE_MAGIC;
    SC_MODE_REG = mode;
    SC_MODE_REG = mode;
}

void GbaCart::ClaimSlot()
{
    // bit 7: slot owned by the ARM9; SRAM 18 cycles, ROM first access 18,
    // second access 6: slow, but every cart copes with it
    REG_EXMEMCNT_GBA = (REG_EXMEMCNT_GBA & ~0xFF) | 0x03 | (0x3 << 2);
}

void GbaCart::ReleaseSlot()
{
    REG_EXMEMCNT_GBA |= 0x80;
}

static void readBytes(u32 offset, char* dst, u32 length)
{
    for (u32 i = 0; i < length; i += 2)
    {
        u16 value = GBA_ROM[(offset + i) >> 1];
        dst[i] = value & 0xFF;
        if (i + 1 < length)
            dst[i + 1] = value >> 8;
    }
}

static void cleanAscii(char* text, u32 length)
{
    for (u32 i = 0; i < length; i++)
    {
        if (text[i] == 0)
            break;
        if (text[i] < 0x20 || text[i] > 0x7E)
            text[i] = ' ';
    }
    // trim the padding
    for (int i = (int)length - 1; i >= 0 && (text[i] == ' ' || text[i] == 0); i--)
        text[i] = 0;
}

GbaCartInfo GbaCart::Detect()
{
    GbaCartInfo info;
    ClaimSlot();

    // The first word of the Nintendo logo, and the fixed value 0x96 at 0xB2;
    // an empty slot reads back as open bus, which matches neither.
    u32 logo = GBA_ROM[2] | (GBA_ROM[3] << 16);
    u16 fixedValue = GBA_ROM[0xB2 >> 1] & 0xFF;
    if (logo != 0x51AEFF24 || fixedValue != 0x96)
        return info;

    info.present = true;
    readBytes(0xA0, info.title, 12);
    info.title[12] = 0;
    cleanAscii(info.title, 12);
    readBytes(0xAC, info.gameCode, 4);
    info.gameCode[4] = 0;
    cleanAscii(info.gameCode, 4);

    char name[16];
    readBytes(SUPERFW_NAME_OFFSET, name, 16);
    info.superFw = memcmp(name, "SUPERFW~DAVIDGF", 16) == 0;
    if (info.superFw)
    {
        u32 word = GBA_ROM[LONGGE_VER_OFFSET >> 1] | (GBA_ROM[(LONGGE_VER_OFFSET >> 1) + 1] << 16);
        if ((word >> 16) == 0x4C47) // "LG"
            info.longgeVersion = word & 0xFFFF;
    }
    return info;
}

bool GbaCart::WriteHandoff(const t_lg_handoff& handoff)
{
    ClaimSlot();
    const u16* src = (const u16*)&handoff;
    vu16* dst = (vu16*)LGH_ADDR;
    u32 halfwords = sizeof(t_lg_handoff) / 2;

    // SDRAM mapped and writable, SD interface off (with it on, the upper
    // 16 MiB are the SD registers). The SDRAM takes no byte writes.
    setSupercardMode(SC_MODE_SDRAM_RW);
    for (u32 i = 0; i < halfwords; i++)
        dst[i] = src[i];
    bool same = true;
    for (u32 i = 0; i < halfwords; i++)
    {
        if (dst[i] != src[i])
        {
            same = false;
            break;
        }
    }
    if (!same)
        dst[0] = 0; // no half written block for the firmware to trust
    setSupercardMode(SC_MODE_FLASH);
    return same;
}
