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
#define RESCUE_WORD_OFFSET  0xDC
#define RESCUE_MAIN_OFFSET  0x20000

static void setSupercardMode(u16 mode)
{
    SC_MODE_REG = SC_MODE_MAGIC;
    SC_MODE_REG = SC_MODE_MAGIC;
    SC_MODE_REG = mode;
    SC_MODE_REG = mode;
}

void GbaCart::ClaimSlot()
{
    // bit 7 clear: slot owned by the ARM9; SRAM 18 cycles, ROM first access
    // 10, second access 6, no PHI. The first access has to be 10 cycles: the
    // SuperChis SDRAM drives the bus only for a short while, so with 6 or 8
    // the NDS reads the address still on the bus and with 18 it reads ffff
    // (measured over USB on a DS Lite, Longge DS 0.8); flash reads either way
    REG_EXMEMCNT_GBA = (REG_EXMEMCNT_GBA & ~0xFF) | 0x03;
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
        // With the rescue loader ("RC" at 0xDC) the flash starts with it, and the
        // header there keeps the version the loader was written with: the main
        // firmware's own header is 128 KiB further.
        u32 base = 0;
        u32 rescue = GBA_ROM[RESCUE_WORD_OFFSET >> 1] | (GBA_ROM[(RESCUE_WORD_OFFSET >> 1) + 1] << 16);
        if ((rescue >> 16) == 0x5243) // "RC"
            base = RESCUE_MAIN_OFFSET;
        u32 at = (base + LONGGE_VER_OFFSET) >> 1;
        u32 word = GBA_ROM[at] | (GBA_ROM[at + 1] << 16);
        if ((word >> 16) == 0x4C47) // "LG"
            info.longgeVersion = word & 0xFFFF;
    }
    return info;
}

static const u32 kCanaries[3] = { LGH_CANARY_A, LGH_CANARY_B, LGH_CANARY_C };

static void writeCanary(int index, u16 seed)
{
    vu16* dst = (vu16*)kCanaries[index];
    u16 blockSeed = seed + index;
    dst[0] = LGH_CANARY_TAG;
    dst[1] = blockSeed;
    for (u32 i = 2; i < LGH_CANARY_HW; i++)
        dst[i] = lgh_canary(i, blockSeed);
}

static u32 countCanary(int index, u16 seed)
{
    vu16* src = (vu16*)kCanaries[index];
    u16 blockSeed = seed + index;
    if (src[0] != LGH_CANARY_TAG || src[1] != blockSeed)
        return 0;
    u32 good = 2;
    for (u32 i = 2; i < LGH_CANARY_HW; i++)
        good += src[i] == lgh_canary(i, blockSeed);
    return good;
}

static u32 countHandoff(const t_lg_handoff& handoff)
{
    const u16* src = (const u16*)&handoff;
    vu16* dst = (vu16*)LGH_ADDR;
    u32 good = 0;
    for (u32 i = 0; i < sizeof(t_lg_handoff) / 2; i++)
        good += dst[i] == src[i];
    return good;
}

GbaHandoffResult GbaCart::WriteHandoff(const t_lg_handoff& handoff, u16 seed)
{
    GbaHandoffResult result;
    ClaimSlot();
    const u16* src = (const u16*)&handoff;
    vu16* dst = (vu16*)LGH_ADDR;
    u32 halfwords = sizeof(t_lg_handoff) / 2;

    // SDRAM mapped and writable, SD interface off (with it on, the upper
    // 16 MiB are the SD registers). The SDRAM takes no byte writes.
    setSupercardMode(SC_MODE_SDRAM_RW);
    for (int i = 0; i < 3; i++)
        writeCanary(i, seed);
    for (u32 i = 0; i < halfwords; i++)
        dst[i] = src[i];
    for (int i = 0; i < 3; i++)
        result.canary[i] = countCanary(i, seed);
    result.handoff = countHandoff(handoff);
    result.first = dst[0];
    // A probe while the NDS can't read the SDRAM: GBA carts get a clock on the
    // PHI pin, the NDS gives none unless told; try each speed (EXMEMCNT bits
    // 5-6), reading twice in case the first read only wakes it.
    u16 exmem = REG_EXMEMCNT_GBA;
    for (int phi = 0; phi < 4; phi++)
    {
        REG_EXMEMCNT_GBA = (exmem & ~0x60) | (phi << 5);
        for (volatile int wait = 0; wait < 1000; wait++)
            ;
        (void)dst[0];
        result.probe[phi] = dst[0];
    }
    REG_EXMEMCNT_GBA = exmem;
    // The read back is only reported, never acted on: on a real SuperChis the
    // NDS reads the SDRAM wrong while the firmware later finds every halfword
    // as written (Longge DS 0.2 cleared the block on a bad read back, and with
    // it the handoff). The firmware checks the checksum.
    setSupercardMode(SC_MODE_FLASH);
    return result;
}

GbaHandoffResult GbaCart::RecheckHandoff(const t_lg_handoff& handoff, u16 seed)
{
    GbaHandoffResult result;
    ClaimSlot();
    setSupercardMode(SC_MODE_SDRAM_RW);
    for (int i = 0; i < 3; i++)
        result.canary[i] = countCanary(i, seed);
    result.handoff = countHandoff(handoff);
    result.first = *(vu16*)LGH_ADDR;
    setSupercardMode(SC_MODE_FLASH);
    return result;
}
