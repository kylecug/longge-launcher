#pragma once
#include "common.h"
#include "fileOps/FileOps.h"

/// @brief The Supercard's flash from the NDS: what firmware is in it, a copy of
///        it on the DS card, and writing a new main firmware after the rescue
///        loader (the first 128 KiB are never touched). The flash commands
///        follow SuperFW's flash.c (SuperChis: no address permutation).

#define GBA_FW_RESCUE_OFFSET   0x20000u          // the main firmware, after the rescue loader
#define GBA_FW_MAX_SIZE        (2u * 1024 * 1024) // the firmware area (SuperChis build)
#define GBA_FW_BACKUP_DIR      "fat:/_pico/longge/flash"
#define GBA_FW_DS_DIR          "fat:/_pico/longge"

struct GbaFlashInfo
{
    bool ok = false;         // CFI answered
    u32 deviceId = 0;
    u32 size = 0;            // bytes
    u32 blockSize = 0;       // bytes
    u32 blockCount = 0;
    u32 regions = 0;
    u32 writeBuffer = 0;     // bytes, 0: word writes only
};

struct GbaFwHeader
{
    bool superFw = false;    // SUPERFW~DAVIDGF
    u32 size = 0;            // image size in the header
    char variant[5] = "";    // "Chis", "SD", "Lite"
    u16 longgeVersion = 0;   // 0: not Longge SC
    u16 rescueVersion = 0;   // 0: no rescue loader in front
};

/// @brief Where a firmware image is read from while it is checked and written: the file is read
///        piece by piece (the whole 2 MiB image won't always fit the DS's main memory), or held in RAM
///        when it comes from a card that is unmounted before the write.
class GbaFwSource
{
public:
    virtual ~GbaFwSource() {}
    virtual bool Read(u32 offset, void* dst, u32 size) = 0;
};

/// @brief A source on a mounted file (opened here, closed with the source). NULL: can't open.
GbaFwSource* gbaFw_openFile(const char* path);

/// @brief A source holding the whole file in RAM (read here). NULL: can't read it or no memory.
GbaFwSource* gbaFw_readFile(const char* path);

/// @brief The same as gbaFw_checksumOk, over size bytes of the source from base.
bool gbaFw_checksumOkSource(GbaFwSource& source, u32 base, u32 size);

/// @brief What firmware a header (512 bytes) describes.
GbaFwHeader gbaFw_parseHeader(const u8* header);

/// @brief The truncated SHA-256 in the header, over size bytes of image.
bool gbaFw_checksumOk(const u8* image, u32 size);

/// @brief Reads the flash's CFI data (the cart is left in flash mode).
GbaFlashInfo gbaFlash_identify();

/// @brief Reads size bytes (even) of the flash at offset.
void gbaFlash_read(u32 offset, void* dst, u32 size);

/// @brief The main firmware in the flash: its header, and whether its checksum
///        holds (read through the flash, with progress).
struct GbaFwFlashCheck
{
    GbaFwHeader boot;        // header at 0
    GbaFwHeader main;        // header at 0x20000 (only with the rescue loader)
    bool mainChecked = false;
    bool mainOk = false;
};
GbaFwFlashCheck gbaFw_checkFlash(IFileProgress* progress);

/// @brief Copies the flash's first size bytes to a new file in
///        GBA_FW_BACKUP_DIR (the newest 3 are kept). path: the file made.
FileResult gbaFlash_backup(u32 size, char* path, int pathSize, IFileProgress* progress);

enum class GbaFwUpdateResult
{
    Ok,
    EraseError,
    WriteError,
    VerifyError,
};

/// @brief Writes image[GBA_FW_RESCUE_OFFSET, + mainSize) to the same place of
///        the flash: erase, write (its header last), read back. The caller has
///        checked everything. progress gets stepNames[0..2] (erase, write,
///        check) as the name, and its answer is ignored: it cannot stop.
GbaFwUpdateResult gbaFw_writeMain(GbaFwSource& image, u32 mainSize, const GbaFlashInfo& flash,
    IFileProgress* progress, const char* const* stepNames);

/// @brief Rescue: writes the whole image (rescue loader, header and all) from the start of the
///        flash, with no regard for what the card holds now. For a card whose start was erased
///        and that nothing recognises any more. Erase, write (the first 512 bytes last), read
///        back. Never past GBA_FW_MAX_SIZE, so the NOR games stay.
GbaFwUpdateResult gbaFw_writeFull(GbaFwSource& image, u32 size, const GbaFlashInfo& flash,
    IFileProgress* progress, const char* const* stepNames);
