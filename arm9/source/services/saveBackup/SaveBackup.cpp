#include "common.h"
#include <string.h>
#include <stdlib.h>
#include "rtcIpc.h"
#include "services/clock/Clock.h"
#include "fat/ff.h"
#include "core/mini-printf.h"
#include "SaveBackup.h"

#define BACKUP_FOLDER "/_pico/backups"

// The ARM7 card driver can't reach the DTCM stacks, so the files and the
// buffer live in main RAM.
static FIL sSource;
static FIL sTarget;
static DIR sDir;
static FILINFO sInfo;
static char sPathA[320];
static char sPathB[320];
static constexpr u32 kChunk = 16 * 1024;

void SaveBackup::FormatNowStamp(char* stamp)
{
    // the clock the top screen shows already has the time; asking the RTC again while
    // its own request is out can come back empty
    Clock::Now now;
    if (Clock::Get(now) && now.month >= 1 && now.day >= 1)
    {
        mini_snprintf(stamp, kStampLength + 1, "%04u%02u%02u-%02u%02u",
            (u32)now.year, (u32)now.month, (u32)now.day, (u32)now.hour, (u32)now.minute);
        return;
    }
    rtc_datetime_t dateTime;
    rtc_readDateTime(&dateTime);
    // the rtc holds BCD, which %x shows as the decimal digits
    mini_snprintf(stamp, kStampLength + 1, "20%02x%02x%02x-%02x%02x",
        dateTime.date.year, dateTime.date.month, dateTime.date.monthDay,
        dateTime.time.hour & 0x3F, dateTime.time.minute);
}

static bool buildBackupPath(char* path, u32 length, const char* saveName, const char* stamp)
{
    u32 written = mini_snprintf(path, length, BACKUP_FOLDER "/%s.%s.bak", saveName, stamp);
    return written < length;
}

/// @brief Whether name is "<saveName>.<stamp>.bak"; copies the stamp out.
static bool matchBackupName(const char* name, const char* saveName, char* stamp)
{
    u32 saveLength = strlen(saveName);
    u32 length = strlen(name);
    if (length != saveLength + 1 + SaveBackup::kStampLength + 4)
        return false;
    if (strncasecmp(name, saveName, saveLength) != 0 || name[saveLength] != '.')
        return false;
    const char* s = name + saveLength + 1;
    for (u32 i = 0; i < SaveBackup::kStampLength; i++)
    {
        char c = s[i];
        if (i == 8 ? c != '-' : (c < '0' || c > '9'))
            return false;
    }
    if (strcasecmp(s + SaveBackup::kStampLength, ".bak") != 0)
        return false;
    memcpy(stamp, s, SaveBackup::kStampLength);
    stamp[SaveBackup::kStampLength] = 0;
    return true;
}

u32 SaveBackup::List(const char* saveName, Entry* entries, u32 maxEntries)
{
    u32 count = 0;
    if (f_opendir(&sDir, BACKUP_FOLDER) != FR_OK)
        return 0;
    while (f_readdir(&sDir, &sInfo) == FR_OK && sInfo.fname[0])
    {
        if (sInfo.fattrib & AM_DIR)
            continue;
        Entry entry;
        if (!matchBackupName(sInfo.fname, saveName, entry.stamp))
            continue;
        entry.size = sInfo.fsize;
        // insert, newest first; past maxEntries the oldest falls off
        u32 at = 0;
        while (at < count && strcmp(entries[at].stamp, entry.stamp) > 0)
            at++;
        if (at >= maxEntries)
            continue;
        u32 last = count < maxEntries ? count : maxEntries - 1;
        for (u32 i = last; i > at; i--)
            entries[i] = entries[i - 1];
        entries[at] = entry;
        if (count < maxEntries)
            count++;
    }
    f_closedir(&sDir);
    return count;
}

/// @brief Whether the two open files hold the same bytes; both are at their start.
static bool sameContents(u8* bufferA, u8* bufferB)
{
    if (f_size(&sSource) != f_size(&sTarget))
        return false;
    while (true)
    {
        UINT readA = 0, readB = 0;
        if (f_read(&sSource, bufferA, kChunk / 2, &readA) != FR_OK ||
            f_read(&sTarget, bufferB, kChunk / 2, &readB) != FR_OK)
            return false;
        if (readA != readB || memcmp(bufferA, bufferB, readA) != 0)
            return false;
        if (readA == 0)
            return true;
    }
}

static bool copyFile(const char* from, const char* to, u8* buffer)
{
    if (f_open(&sSource, from, FA_READ) != FR_OK)
        return false;
    if (f_open(&sTarget, to, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK)
    {
        f_close(&sSource);
        return false;
    }
    bool ok = true;
    while (true)
    {
        UINT read = 0, written = 0;
        if (f_read(&sSource, buffer, kChunk, &read) != FR_OK)
        {
            ok = false;
            break;
        }
        if (read == 0)
            break;
        if (f_write(&sTarget, buffer, read, &written) != FR_OK || written != read)
        {
            ok = false;
            break;
        }
    }
    f_close(&sSource);
    if (f_close(&sTarget) != FR_OK)
        ok = false;
    if (!ok)
        f_unlink(to);
    return ok;
}

static void dropOldCopies(const char* saveName)
{
    SaveBackup::Entry entries[SaveBackup::kKeep + 4];
    // list one past what is kept, again and again, so any number of old ones go
    while (true)
    {
        u32 count = SaveBackup::List(saveName, entries, SaveBackup::kKeep + 4);
        if (count <= SaveBackup::kKeep)
            return;
        bool removed = false;
        for (u32 i = SaveBackup::kKeep; i < count; i++)
        {
            if (buildBackupPath(sPathA, sizeof(sPathA), saveName, entries[i].stamp) &&
                f_unlink(sPathA) == FR_OK)
            {
                removed = true;
            }
        }
        if (!removed)
            return;
    }
}

static bool backupInternal(const char* savePath, const char* saveName, const char* stamp, bool force)
{
    FILINFO info;
    if (f_stat(savePath, &info) != FR_OK || info.fsize == 0)
        return true;
    u8* buffer = (u8*)malloc(kChunk);
    if (!buffer)
        return false;
    f_mkdir("/_pico");
    f_mkdir(BACKUP_FOLDER);

    SaveBackup::Entry newest;
    if (!force && SaveBackup::List(saveName, &newest, 1) == 1 &&
        buildBackupPath(sPathA, sizeof(sPathA), saveName, newest.stamp))
    {
        bool same = false;
        if (f_open(&sSource, savePath, FA_READ) == FR_OK)
        {
            if (f_open(&sTarget, sPathA, FA_READ) == FR_OK)
            {
                same = sameContents(buffer, buffer + kChunk / 2);
                f_close(&sTarget);
            }
            f_close(&sSource);
        }
        if (same)
        {
            free(buffer);
            return true;
        }
    }

    bool ok = buildBackupPath(sPathB, sizeof(sPathB), saveName, stamp) &&
        copyFile(savePath, sPathB, buffer);
    free(buffer);
    if (ok)
        dropOldCopies(saveName);
    else
        LOG_ERROR("Couldn't back up %s\n", savePath);
    return ok;
}

bool SaveBackup::Backup(const char* savePath, const char* saveName, const char* stamp)
{
    return backupInternal(savePath, saveName, stamp, false);
}

bool SaveBackup::Restore(const char* savePath, const char* saveName, const char* stamp, const char* nowStamp)
{
    // the copy being restored must not be dropped by the one made of the current save
    char restoreFrom[sizeof(sPathA)];
    if (!buildBackupPath(restoreFrom, sizeof(restoreFrom), saveName, stamp))
        return false;
    FILINFO info;
    if (f_stat(restoreFrom, &info) != FR_OK)
        return false;
    // read it into a temporary first: keeping the current save may drop the oldest copy
    char temp[sizeof(sPathA)];
    mini_snprintf(temp, sizeof(temp), BACKUP_FOLDER "/restore.tmp");
    u8* buffer = (u8*)malloc(kChunk);
    if (!buffer)
        return false;
    bool ok = copyFile(restoreFrom, temp, buffer);
    free(buffer);
    if (!ok)
        return false;
    // same minute as the copy being restored: keep both by nudging the name
    char keepStamp[kStampLength + 1];
    strcpy(keepStamp, nowStamp);
    if (strcmp(keepStamp, stamp) == 0)
        keepStamp[kStampLength - 1] = keepStamp[kStampLength - 1] == '9' ? '8' : keepStamp[kStampLength - 1] + 1;
    if (!backupInternal(savePath, saveName, keepStamp, false))
    {
        f_unlink(temp);
        return false;
    }
    buffer = (u8*)malloc(kChunk);
    ok = buffer && copyFile(temp, savePath, buffer);
    free(buffer);
    f_unlink(temp);
    return ok;
}
