#include "common.h"
#include <string.h>
#include <stdlib.h>
#include "core/mini-printf.h"
#include "rtcIpc.h"
#include "GbaFiles.h"
#include "GbaCart.h"
#include "GbaSaves.h"

#define FW_SETTINGS     "gba:/.superfw/settings.txt"
#define FW_PENDING_SAVE "gba:/.superfw/pending-save.txt"
#define KEEP_BACKUPS    10

#define SC_MODE_REG     (*(vu16*)0x09FFFFFE)
#define GBA_SRAM        ((vu8*)0x0A000000)

/// @brief The firmware's save_path_policy: 0 /SAVEGAME/, 1 /SAVES/, 2 next to the ROM.
static int savePolicy()
{
    FIL fil;
    if (f_open(&fil, FW_SETTINGS, FA_READ) != FR_OK)
        return 0;
    static char sText[2048];
    UINT got = 0;
    f_read(&fil, sText, sizeof(sText) - 1, &got);
    f_close(&fil);
    sText[got] = 0;
    const char* p = strstr(sText, "save_path_policy=");
    if (!p)
        return 0;
    int value = p[17] - '0';
    return value >= 0 && value <= 2 ? value : 0;
}

void gbaSaves_savePath(const char* gamePath, char* savePath, int size)
{
    static const char* const kDirs[2] = { "gba:/SAVEGAME/", "gba:/SAVES/" };
    int policy = savePolicy();
    if (policy == 2)
        mini_snprintf(savePath, size, "%s", gamePath);
    else
        mini_snprintf(savePath, size, "%s%s", kDirs[policy], gbaPath_name(gamePath));
    // the extension becomes .sav
    char* name = (char*)gbaPath_name(savePath);
    char* dot = strrchr(name, '.');
    if (dot && dot > name)
        *dot = 0;
    int length = strlen(savePath);
    mini_snprintf(savePath + length, size - length, ".sav");
}

static int bcdValue(u8 value)
{
    return (value >> 4) * 10 + (value & 0xF);
}

void gbaSaves_timeStamp(char* dst, int size)
{
    rtc_datetime_t dt;
    rtc_readDateTime(&dt);
    mini_snprintf(dst, size, "%04d-%02d-%02d %02d%02d%02d", 2000 + bcdValue(dt.date.year),
        bcdValue(dt.date.month), bcdValue(dt.date.monthDay), bcdValue(dt.time.hour & 0x3F),
        bcdValue(dt.time.minute), bcdValue(dt.time.second));
}

/// @brief The folder for a game's backups: its name without the extension.
static void backupDir(char* dst, int size, const char* anyPath)
{
    char base[GBA_PATH_MAX];
    mini_snprintf(base, sizeof(base), "%s", gbaPath_name(anyPath));
    char* dot = strrchr(base, '.');
    if (dot && dot > base)
        *dot = 0;
    gbaPath_join(dst, size, GBA_SAVE_BACKUP_DIR, base);
}

/// @brief Deletes the oldest backups beyond KEEP_BACKUPS (names start with the date).
void gbaSaves_prune(const char* dir, int keep)
{
    GbaDirList* list = new GbaDirList();
    if (list->Load(dir, nullptr, false))
    {
        int files = 0;
        for (int i = 0; i < list->Count(); i++)
            files += !list->At(i).dir;
        // sorted by name, oldest first
        char path[GBA_PATH_MAX];
        for (int i = 0; i < list->Count() && files > keep; i++)
        {
            if (list->At(i).dir)
                continue;
            gbaPath_join(path, sizeof(path), dir, list->Name(i));
            f_unlink(path);
            files--;
        }
    }
    delete list;
}

/// @brief The cart's SRAM, both 64 KB banks (SuperChis switches them with
///        mode 0x70 / 0x78), into a file.
static bool dumpSram(const char* target)
{
    u8* buffer = (u8*)malloc(64 * 1024);
    if (!buffer)
        return false;
    FIL fil;
    bool ok = f_open(&fil, target, FA_WRITE | FA_CREATE_ALWAYS) == FR_OK;
    for (int bank = 0; bank < 2 && ok; bank++)
    {
        GbaCart::ClaimSlot();
        u16 mode = 0x70 | (bank << 3);
        SC_MODE_REG = 0xA55A;
        SC_MODE_REG = 0xA55A;
        SC_MODE_REG = mode;
        SC_MODE_REG = mode;
        for (int i = 0; i < 64 * 1024; i++)
            buffer[i] = GBA_SRAM[i];
        // back to flash with the SD interface on (the GBA card's SD card is used next)
        SC_MODE_REG = 0xA55A;
        SC_MODE_REG = 0xA55A;
        SC_MODE_REG = 0x2;
        SC_MODE_REG = 0x2;
        UINT written = 0;
        ok = f_write(&fil, buffer, 64 * 1024, &written) == FR_OK && written == 64 * 1024;
    }
    if (f_close(&fil) != FR_OK)
        ok = false;
    free(buffer);
    if (!ok)
        f_unlink(target);
    return ok;
}

GbaSaveBackupResult gbaSaves_backup(const char* gamePath)
{
    GbaSaveBackupResult result;
    char stamp[32];
    gbaSaves_timeStamp(stamp, sizeof(stamp));
    char save[GBA_PATH_MAX], dir[GBA_PATH_MAX], target[GBA_PATH_MAX], name[64];

    // the game's save as it is on the SD card
    gbaSaves_savePath(gamePath, save, sizeof(save));
    if (gbaPath_exists(save))
    {
        backupDir(dir, sizeof(dir), gamePath);
        gbaFiles_mkdirs(dir);
        mini_snprintf(name, sizeof(name), "%s.sav", stamp);
        gbaPath_join(target, sizeof(target), dir, name);
        if (gbaFiles_copyFile(save, target, nullptr, 0, 1) == GbaFileResult::Ok)
            result.files++;
        else
            result.error = true;
        gbaSaves_prune(dir, KEEP_BACKUPS);
    }

    // a game still in the SRAM: the firmware writes it to the SD card at its
    // next start, so the file above may be one session behind
    FIL fil;
    if (f_open(&fil, FW_PENDING_SAVE, FA_READ) == FR_OK)
    {
        char content[GBA_PATH_MAX];
        UINT got = 0;
        f_read(&fil, content, sizeof(content) - 1, &got);
        f_close(&fil);
        content[got] = 0;
        char* end = strchr(content, '\n');
        if (end)
            *end = 0;
        if (content[0] == '/')
        {
            // the line is the save's path without ".sav" ("/SAVEGAME/Game"):
            // the same folder as the game's own backups
            gbaPath_join(dir, sizeof(dir), GBA_SAVE_BACKUP_DIR, gbaPath_name(content));
            gbaFiles_mkdirs(dir);
            mini_snprintf(name, sizeof(name), "%s sram.sav", stamp);
            gbaPath_join(target, sizeof(target), dir, name);
            if (dumpSram(target))
                result.files++;
            else
                result.error = true;
            gbaSaves_prune(dir, KEEP_BACKUPS);
        }
    }
    return result;
}
