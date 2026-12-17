// The Supercard's flash from the NDS. The flash commands and the image checks
// follow SuperFW's flash.c and Longge SC's menu.c (GPLv3, see
// licenses/SuperFW-GPLv3.txt).

#include "common.h"
#include <string.h>
#include <stdlib.h>
#include <new>
#include "core/mini-printf.h"
#include "VBlank.h"
#include "fat/ff.h"
#include "GbaCart.h"
#include "GbaSaves.h"
#include "GbaFirmware.h"
extern "C" {
#include "fw/sha256.h"
}

#define FLASH_U16           ((vu16*)0x08000000)
#define SC_MODE_REG         (*(vu16*)0x09FFFFFE)
// Supercard mode bits: 1 SDRAM mapped (else flash), 2 SD interface, 4 writable
#define SC_MODE_FLASH       0x0
#define SC_MODE_FLASH_WE    0x4

// SuperFW image header (t_superfw_header in flash.c)
#define HDR_SIZE            0xCC
#define HDR_VARIANT         0xD0
#define HDR_LONGGE          0xD8 // "LG" << 16 | version
#define HDR_RESCUE          0xDC // "RC" << 16 | version
#define HDR_CHECKSUM        0xE0 // 16 bytes
#define HDR_MAGIC           0xF0 // "SUPERFW~DAVIDGF\0"

#define ERASE_TIMEOUT_FRAMES 300 // 5 s (a sector takes up to about 4)

static void setMode(u16 mode)
{
    SC_MODE_REG = 0xA55A;
    SC_MODE_REG = 0xA55A;
    SC_MODE_REG = mode;
    SC_MODE_REG = mode;
}

static u32 read32(const u8* p)
{
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((u32)p[3] << 24);
}

GbaFwHeader gbaFw_parseHeader(const u8* h)
{
    GbaFwHeader header;
    if (memcmp(h + HDR_MAGIC, "SUPERFW~DAVIDGF", 16) != 0)
        return header;
    header.superFw = true;
    header.size = read32(h + HDR_SIZE);
    memcpy(header.variant, h + HDR_VARIANT, 4);
    header.variant[4] = 0;
    for (int i = 0; i < 4; i++)
        if (header.variant[i] < 0x20 || header.variant[i] > 0x7E)
            header.variant[i] = 0;
    u32 lg = read32(h + HDR_LONGGE);
    if ((lg >> 16) == 0x4C47)
        header.longgeVersion = lg & 0xFFFF;
    u32 rc = read32(h + HDR_RESCUE);
    if ((rc >> 16) == 0x5243)
        header.rescueVersion = (rc & 0xFFFF) ? (rc & 0xFFFF) : 1;
    return header;
}

// The checksum: SHA-256 of the image with its 16 checksum bytes zeroed, truncated to 16 bytes
static void checksumStart(SHA256_State* st, const u8* header)
{
    static const u8 kZero[16] = { 0 };
    sha256_init(st);
    sha256_transform(st, header, HDR_CHECKSUM);
    sha256_transform(st, kZero, 16);
    sha256_transform(st, header + HDR_MAGIC, 512 - HDR_MAGIC);
}

namespace
{
class FileSource : public GbaFwSource
{
public:
    FIL fil = {};
    ~FileSource() { f_close(&fil); }
    bool Read(u32 offset, void* dst, u32 size) override
    {
        UINT got = 0;
        if (f_lseek(&fil, offset) != FR_OK || f_read(&fil, dst, size, &got) != FR_OK)
            return false;
        if (got == size)
            return true;
        // the odd last byte of an image is written as a halfword: the rest reads as zero
        if (offset + got != f_size(&fil))
            return false;
        memset((u8*)dst + got, 0, size - got);
        return true;
    }
};

class RamSource : public GbaFwSource
{
public:
    u8* data = nullptr;
    u32 size = 0;
    ~RamSource() { free(data); }
    bool Read(u32 offset, void* dst, u32 n) override
    {
        if (offset > size || offset + n > size + 1)
            return false;
        u32 have = size - offset < n ? size - offset : n;
        memcpy(dst, data + offset, have);
        memset((u8*)dst + have, 0, n - have);
        return true;
    }
};

}

GbaFwSource* gbaFw_openFile(const char* path)
{
    FileSource* source = new (std::nothrow) FileSource();
    if (!source)
        return nullptr;
    if (f_open(&source->fil, path, FA_READ) != FR_OK)
    {
        delete source; // f_close on a FIL that never opened is refused harmlessly
        return nullptr;
    }
    return source;
}

GbaFwSource* gbaFw_readFile(const char* path)
{
    FIL fil;
    if (f_open(&fil, path, FA_READ) != FR_OK)
        return nullptr;
    RamSource* source = new (std::nothrow) RamSource();
    u32 size = f_size(&fil);
    if (!source || !(source->data = (u8*)malloc(size)))
    {
        delete source;
        f_close(&fil);
        return nullptr;
    }
    UINT got = 0;
    bool ok = f_read(&fil, source->data, size, &got) == FR_OK && got == size;
    f_close(&fil);
    source->size = size;
    if (!ok)
    {
        delete source;
        return nullptr;
    }
    return source;
}

bool gbaFw_checksumOkSource(GbaFwSource& source, u32 base, u32 size)
{
    u8 header[512];
    if (size < 512 || !source.Read(base, header, 512) || read32(header + HDR_SIZE) != size)
        return false;
    SHA256_State st;
    checksumStart(&st, header);
    u8* chunk = (u8*)malloc(4096);
    if (!chunk)
        return false;
    bool ok = true;
    for (u32 off = 512; off < size && ok; off += 4096)
    {
        u32 n = size - off < 4096 ? size - off : 4096;
        ok = source.Read(base + off, chunk, n);
        if (ok)
            sha256_transform(&st, chunk, n);
    }
    free(chunk);
    if (!ok)
        return false;
    u8 hash[32];
    sha256_finalize(&st, hash);
    return memcmp(hash, header + HDR_CHECKSUM, 16) == 0;
}

bool gbaFw_checksumOk(const u8* image, u32 size)
{
    if (size < 512 || read32(image + HDR_SIZE) != size)
        return false;
    SHA256_State st;
    checksumStart(&st, image);
    sha256_transform(&st, image + 512, size - 512);
    u8 hash[32];
    sha256_finalize(&st, hash);
    return memcmp(hash, image + HDR_CHECKSUM, 16) == 0;
}

// ---------------------------------------------------------------------------
// Flash commands (AMD style, as SuperFW's flash.c: no address permutation on
// the SuperChis)

static void flashReset()
{
    for (int i = 0; i < 32; i++)
        FLASH_U16[0] = 0x00F0;
}

static bool flashIdle()
{
    // Q6 stops toggling when the operation is over
    return FLASH_U16[0] == FLASH_U16[0];
}

GbaFlashInfo gbaFlash_identify()
{
    GbaFlashInfo info;
    GbaCart::ClaimSlot();
    setMode(SC_MODE_FLASH_WE);
    flashReset();
    FLASH_U16[0x555] = 0x00AA;
    FLASH_U16[0x2AA] = 0x0055;
    FLASH_U16[0x555] = 0x0090;
    info.deviceId = (FLASH_U16[0x000] << 16) | FLASH_U16[0x001];
    flashReset();

    FLASH_U16[0x555] = 0x0098; // CFI
    if ((FLASH_U16[0x10] & 0xFF) == 'Q' && (FLASH_U16[0x11] & 0xFF) == 'R' && (FLASH_U16[0x12] & 0xFF) == 'Y')
    {
        info.ok = true;
        info.size = 1u << (FLASH_U16[0x27] & 0xFF);
        info.regions = FLASH_U16[0x2C] & 0xFF;
        info.blockCount = ((FLASH_U16[0x2D] & 0xFF) | ((FLASH_U16[0x2E] & 0xFF) << 8)) + 1;
        info.blockSize = ((FLASH_U16[0x2F] & 0xFF) | ((FLASH_U16[0x30] & 0xFF) << 8)) << 8;
        if (!info.blockSize)
            info.blockSize = 128;
        u32 wb = FLASH_U16[0x2A] & 0xFF;
        info.writeBuffer = wb ? (1u << wb) : 0;
    }
    flashReset();
    setMode(SC_MODE_FLASH);
    return info;
}

void gbaFlash_read(u32 offset, void* dst, u32 size)
{
    GbaCart::ClaimSlot();
    setMode(SC_MODE_FLASH);
    flashReset();
    u8* out = (u8*)dst;
    for (u32 i = 0; i < size; i += 2)
    {
        u16 v = FLASH_U16[(offset + i) >> 1];
        out[i] = v & 0xFF;
        if (i + 1 < size)
            out[i + 1] = v >> 8;
    }
}

static bool eraseSector(u32 offset)
{
    flashReset();
    FLASH_U16[0x555] = 0x00AA;
    FLASH_U16[0x2AA] = 0x0055;
    FLASH_U16[0x555] = 0x0080;
    FLASH_U16[0x555] = 0x00AA;
    FLASH_U16[0x2AA] = 0x0055;
    FLASH_U16[offset >> 1] = 0x0030;
    bool done = false;
    for (int frame = 0; frame < ERASE_TIMEOUT_FRAMES && !done; frame++)
    {
        VBlank::Wait();
        done = flashIdle();
    }
    flashReset();
    if (!done)
        return false;
    // every halfword reads ffff
    for (u32 i = 0; i < 64; i++)
        if (FLASH_U16[(offset >> 1) + i] != 0xFFFF)
            return false;
    return true;
}

// size bytes (even, inside one write buffer and one sector) from src to the flash at offset
static bool programBuffer(u32 offset, const u8* src, u32 size)
{
    vu16* ptr = &FLASH_U16[offset >> 1];
    FLASH_U16[0x555] = 0x00AA;
    FLASH_U16[0x2AA] = 0x0055;
    *ptr = 0x0025;          // write buffer
    *ptr = size / 2 - 1;    // halfwords - 1
    for (u32 i = 0; i < size; i += 2)
        *ptr++ = src[i] | (src[i + 1] << 8);
    *(ptr - 1) = 0x0029;    // confirm
    bool done = false;
    for (int i = 0; i < 64 * 1024 && !done; i++)
        done = flashIdle();
    FLASH_U16[0] = 0x00F0;
    return done;
}

static bool programWord(u32 offset, u16 value)
{
    FLASH_U16[0x555] = 0x00AA;
    FLASH_U16[0x2AA] = 0x0055;
    FLASH_U16[0x555] = 0x00A0;
    FLASH_U16[offset >> 1] = value;
    bool done = false;
    for (int i = 0; i < 16 * 1024 && !done; i++)
        done = flashIdle();
    FLASH_U16[0] = 0x00F0;
    return done && FLASH_U16[offset >> 1] == value;
}

static bool program(u32 offset, const u8* src, u32 size, u32 writeBuffer)
{
    u32 chunk = writeBuffer > 512 ? 512 : writeBuffer;
    for (u32 done = 0; done < size;)
    {
        if (chunk >= 32 && !((offset + done) % chunk))
        {
            u32 n = size - done < chunk ? size - done : chunk;
            if (!programBuffer(offset + done, src + done, n))
                return false;
            done += n;
        }
        else
        {
            if (!programWord(offset + done, src[done] | (src[done + 1] << 8)))
                return false;
            done += 2;
        }
    }
    return true;
}

static bool verify(u32 offset, const u8* src, u32 size)
{
    for (u32 i = 0; i < size; i += 2)
        if (FLASH_U16[(offset + i) >> 1] != (src[i] | (src[i + 1] << 8)))
            return false;
    return true;
}

GbaFwUpdateResult gbaFw_writeMain(GbaFwSource& image, u32 mainSize, const GbaFlashInfo& flash,
    IFileProgress* progress, const char* const* stepNames)
{
    const u32 base = GBA_FW_RESCUE_OFFSET;
    mainSize = (mainSize + 1) & ~1;
    // the pieces come from the source: read the header first, and the buffer, before anything is erased
    u8* chunk = (u8*)malloc(16 * 1024);
    u8 header[512];
    if (!chunk || !image.Read(base, header, 512))
    {
        free(chunk);
        return GbaFwUpdateResult::WriteError;
    }
    const u32 sectors = (mainSize + flash.blockSize - 1) / flash.blockSize;
    GbaFwUpdateResult result = GbaFwUpdateResult::Ok;

    GbaCart::ClaimSlot();
    setMode(SC_MODE_FLASH_WE);
    flashReset();

    // 1: erase (never below 128 KiB)
    for (u32 s = 0; s < sectors; s++)
    {
        progress->Progress(stepNames[0], s, sectors, 0, 3);
        setMode(SC_MODE_FLASH_WE);
        if (base + s * flash.blockSize < GBA_FW_RESCUE_OFFSET || !eraseSector(base + s * flash.blockSize))
        {
            result = GbaFwUpdateResult::EraseError;
            break;
        }
    }

    // 2: write, the first 512 bytes (the header) last: a cut write leaves no valid header
    if (result == GbaFwUpdateResult::Ok)
    {
        const u32 step = 16 * 1024;
        for (u32 off = 512; off < mainSize; off += step)
        {
            progress->Progress(stepNames[1], off, mainSize, 1, 3);
            setMode(SC_MODE_FLASH_WE);
            u32 n = mainSize - off < step ? mainSize - off : step;
            if (!image.Read(base + off, chunk, n) || !program(base + off, chunk, n, flash.writeBuffer))
            {
                result = GbaFwUpdateResult::WriteError;
                break;
            }
        }
        if (result == GbaFwUpdateResult::Ok && !program(base, header, 512, flash.writeBuffer))
            result = GbaFwUpdateResult::WriteError;
    }

    // 3: read it all back
    if (result == GbaFwUpdateResult::Ok)
    {
        setMode(SC_MODE_FLASH);
        flashReset();
        const u32 step = 16 * 1024;
        for (u32 off = 0; off < mainSize; off += step)
        {
            progress->Progress(stepNames[2], off, mainSize, 2, 3);
            u32 n = mainSize - off < step ? mainSize - off : step;
            // the file is read with the flash in its read mode: reading the card's SD is not
            // possible with the GBA bus on the flash, so a file source must be on the DS card
            if (!image.Read(base + off, chunk, n) || !verify(base + off, chunk, n))
            {
                result = GbaFwUpdateResult::VerifyError;
                break;
            }
        }
    }
    flashReset();
    setMode(SC_MODE_FLASH);
    free(chunk);
    return result;
}

GbaFwFlashCheck gbaFw_checkFlash(IFileProgress* progress)
{
    GbaFwFlashCheck check;
    u8* header = (u8*)malloc(512);
    if (!header)
        return check;
    gbaFlash_read(0, header, 512);
    check.boot = gbaFw_parseHeader(header);
    u32 mainBase = 0;
    if (check.boot.superFw && check.boot.rescueVersion)
    {
        mainBase = GBA_FW_RESCUE_OFFSET;
        gbaFlash_read(mainBase, header, 512);
        check.main = gbaFw_parseHeader(header);
    }
    else
        check.main = check.boot;

    if (check.main.superFw && check.main.size >= 512 && check.main.size <= GBA_FW_MAX_SIZE)
    {
        // the checksum, read through the flash 4 KiB at a time
        u8* chunk = (u8*)malloc(4096);
        if (chunk)
        {
            SHA256_State st;
            checksumStart(&st, header);
            for (u32 off = 512; off < check.main.size; off += 4096)
            {
                if (progress)
                    progress->Progress("", off, check.main.size, 0, 1);
                u32 n = check.main.size - off < 4096 ? check.main.size - off : 4096;
                gbaFlash_read(mainBase + off, chunk, n);
                sha256_transform(&st, chunk, n);
            }
            u8 hash[32];
            sha256_finalize(&st, hash);
            check.mainChecked = true;
            check.mainOk = memcmp(hash, header + HDR_CHECKSUM, 16) == 0;
            free(chunk);
        }
    }
    free(header);
    return check;
}

FileResult gbaFlash_backup(u32 size, char* path, int pathSize, IFileProgress* progress)
{
    fileOps_mkdirs(GBA_FW_BACKUP_DIR);
    char stamp[32];
    gbaSaves_timeStamp(stamp, sizeof(stamp));
    mini_snprintf(path, pathSize, "%s/%s flash %uK.bin", GBA_FW_BACKUP_DIR, stamp, (unsigned)(size / 1024));
    u8* chunk = (u8*)malloc(32 * 1024);
    if (!chunk)
        return FileResult::ReadError;
    FIL fil;
    if (f_open(&fil, path, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK)
    {
        free(chunk);
        return FileResult::WriteError;
    }
    FileResult result = FileResult::Ok;
    u32 sum = 0;
    for (u32 off = 0; off < size && result == FileResult::Ok; off += 32 * 1024)
    {
        if (progress && !progress->Progress(path_name(path), off, size, 0, 1))
        {
            result = FileResult::Cancelled;
            break;
        }
        u32 n = size - off < 32 * 1024 ? size - off : 32 * 1024;
        gbaFlash_read(off, chunk, n);
        for (u32 i = 0; i < n; i++)
            sum = sum * 31 + chunk[i];
        UINT written = 0;
        if (f_write(&fil, chunk, n, &written) != FR_OK || written != n)
            result = FileResult::WriteError;
    }
    if (f_close(&fil) != FR_OK && result == FileResult::Ok)
        result = FileResult::WriteError;

    // read the copy back
    if (result == FileResult::Ok && f_open(&fil, path, FA_READ) == FR_OK)
    {
        u32 check = 0;
        UINT got = 0;
        u32 total = 0;
        while (f_read(&fil, chunk, 32 * 1024, &got) == FR_OK && got)
        {
            for (u32 i = 0; i < got; i++)
                check = check * 31 + chunk[i];
            total += got;
        }
        f_close(&fil);
        if (check != sum || total != size)
            result = FileResult::VerifyError;
    }
    free(chunk);
    if (result != FileResult::Ok)
        f_unlink(path);
    else
        gbaSaves_prune(GBA_FW_BACKUP_DIR, 3);
    return result;
}

GbaFwUpdateResult gbaFw_writeFull(GbaFwSource& image, u32 size, const GbaFlashInfo& flash,
    IFileProgress* progress, const char* const* stepNames)
{
    size = (size + 1) & ~1;
    if (size < 512 || size > GBA_FW_MAX_SIZE || !flash.blockSize)
        return GbaFwUpdateResult::EraseError;
    const u32 sectors = (size + flash.blockSize - 1) / flash.blockSize;
    if (sectors * flash.blockSize > GBA_FW_MAX_SIZE)
        return GbaFwUpdateResult::EraseError; // the NOR table and games start there
    u8* chunk = (u8*)malloc(16 * 1024);
    u8 header[512];
    if (!chunk || !image.Read(0, header, 512))
    {
        free(chunk);
        return GbaFwUpdateResult::WriteError;
    }
    GbaFwUpdateResult result = GbaFwUpdateResult::Ok;

    GbaCart::ClaimSlot();
    setMode(SC_MODE_FLASH_WE);
    flashReset();

    // 1: erase, from the very start
    for (u32 s = 0; s < sectors; s++)
    {
        progress->Progress(stepNames[0], s, sectors, 0, 3);
        setMode(SC_MODE_FLASH_WE);
        if (!eraseSector(s * flash.blockSize))
        {
            result = GbaFwUpdateResult::EraseError;
            break;
        }
    }

    // 2: write, the first 512 bytes (the cart header the GBA checks) last
    if (result == GbaFwUpdateResult::Ok)
    {
        const u32 step = 16 * 1024;
        for (u32 off = 512; off < size; off += step)
        {
            progress->Progress(stepNames[1], off, size, 1, 3);
            setMode(SC_MODE_FLASH_WE);
            u32 n = size - off < step ? size - off : step;
            if (!image.Read(off, chunk, n) || !program(off, chunk, n, flash.writeBuffer))
            {
                result = GbaFwUpdateResult::WriteError;
                break;
            }
        }
        setMode(SC_MODE_FLASH_WE);
        if (result == GbaFwUpdateResult::Ok && !program(0, header, 512, flash.writeBuffer))
            result = GbaFwUpdateResult::WriteError;
    }

    // 3: read it all back
    if (result == GbaFwUpdateResult::Ok)
    {
        setMode(SC_MODE_FLASH);
        flashReset();
        const u32 step = 16 * 1024;
        for (u32 off = 0; off < size; off += step)
        {
            progress->Progress(stepNames[2], off, size, 2, 3);
            u32 n = size - off < step ? size - off : step;
            if (!image.Read(off, chunk, n) || !verify(off, chunk, n))
            {
                result = GbaFwUpdateResult::VerifyError;
                break;
            }
        }
    }
    flashReset();
    setMode(SC_MODE_FLASH);
    free(chunk);
    return result;
}
