#include "common.h"
#include <string.h>
#include <stdlib.h>
#include <malloc.h>
#include "rtcIpc.h"
#include "fileOps/FileOps.h"

// ---------------------------------------------------------------------------
// File dates: the DS clock (FatFs asks for it when it writes)

static int bcdValue(u8 value)
{
    return (value >> 4) * 10 + (value & 0xF);
}

extern "C" DWORD get_fattime(void)
{
    rtc_datetime_t dt;
    rtc_readDateTime(&dt);
    int year = 2000 + bcdValue(dt.date.year);
    int month = bcdValue(dt.date.month);
    int day = bcdValue(dt.date.monthDay);
    int hour = bcdValue(dt.time.hour & 0x3F);
    int minute = bcdValue(dt.time.minute);
    int second = bcdValue(dt.time.second);
    if (month < 1 || month > 12 || day < 1 || day > 31 || hour > 23 || minute > 59 || second > 59)
        return (DWORD)(2024 - 1980) << 25 | (DWORD)1 << 21 | (DWORD)1 << 16;
    return (DWORD)(year - 1980) << 25 | (DWORD)month << 21 | (DWORD)day << 16
        | (DWORD)hour << 11 | (DWORD)minute << 5 | (DWORD)(second / 2);
}

// ---------------------------------------------------------------------------
// Paths

void path_join(char* dst, int dstSize, const char* dir, const char* name)
{
    int length = strlen(dir);
    if (length >= dstSize)
        length = dstSize - 1;
    memmove(dst, dir, length);
    if (length > 0 && dst[length - 1] != '/' && length < dstSize - 1)
        dst[length++] = '/';
    int nameLength = strlen(name);
    if (length + nameLength >= dstSize)
        nameLength = dstSize - 1 - length;
    memcpy(dst + length, name, nameLength);
    dst[length + nameLength] = 0;
}

bool path_up(char* path)
{
    char* root = strchr(path, ':');
    root = root ? root + 1 : path; // the '/' after the volume
    int length = strlen(path);
    while (length > 1 && path[length - 1] == '/' && path + length - 1 > root)
        path[--length] = 0;
    char* slash = strrchr(path, '/');
    if (!slash || slash <= root)
    {
        if (root[0] == '/' && root[1] != 0)
        {
            root[1] = 0;
            return true;
        }
        return false;
    }
    *slash = 0;
    return true;
}

const char* path_name(const char* path)
{
    const char* slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

const char* path_ext(const char* path)
{
    const char* name = path_name(path);
    const char* dot = strrchr(name, '.');
    return dot && dot != name ? dot + 1 : "";
}

static int lowerAscii(int c)
{
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

int path_compare(const char* a, const char* b)
{
    while (*a && *b)
    {
        if (*a >= '0' && *a <= '9' && *b >= '0' && *b <= '9')
        {
            // numbers by value
            const char* na = a;
            const char* nb = b;
            while (*na == '0')
                na++;
            while (*nb == '0')
                nb++;
            const char* ea = na;
            const char* eb = nb;
            while (*ea >= '0' && *ea <= '9')
                ea++;
            while (*eb >= '0' && *eb <= '9')
                eb++;
            if (ea - na != eb - nb)
                return (ea - na) - (eb - nb);
            for (; na < ea; na++, nb++)
                if (*na != *nb)
                    return *na - *nb;
            a = ea;
            b = eb;
            continue;
        }
        int ca = lowerAscii((u8)*a);
        int cb = lowerAscii((u8)*b);
        if (ca != cb)
            return ca - cb;
        a++;
        b++;
    }
    return (u8)*a - (u8)*b;
}

bool path_exists(const char* path)
{
    FILINFO info;
    return f_stat(path, &info) == FR_OK;
}

// ---------------------------------------------------------------------------
// Folder lists

DirList::DirList()
{
    _entries = (DirEntry*)malloc(sizeof(DirEntry) * kMaxEntries);
    _pool = (char*)malloc(kPoolSize);
}

DirList::~DirList()
{
    free(_entries);
    free(_pool);
}

static DirList* sSortList;

static int compareEntries(const void* a, const void* b)
{
    const DirEntry* ea = (const DirEntry*)a;
    const DirEntry* eb = (const DirEntry*)b;
    if (ea->dir != eb->dir)
        return ea->dir ? -1 : 1;
    int index = ea - &sSortList->At(0);
    int indexB = eb - &sSortList->At(0);
    return path_compare(sSortList->Name(index), sSortList->Name(indexB));
}

bool DirList::Load(const char* path, const char* const* extensions, bool showHidden)
{
    _count = 0;
    _poolUsed = 0;
    _truncated = false;
    if (!_entries || !_pool)
        return false;

    DIR dir;
    if (f_opendir(&dir, path) != FR_OK)
        return false;
    FILINFO info;
    while (f_readdir(&dir, &info) == FR_OK && info.fname[0])
    {
        if (!showHidden && (info.fname[0] == '.' || (info.fattrib & (AM_HID | AM_SYS))))
            continue;
        bool isDir = (info.fattrib & AM_DIR) != 0;
        if (!isDir && extensions)
        {
            const char* ext = path_ext(info.fname);
            bool keep = false;
            for (int i = 0; extensions[i]; i++)
            {
                if (!strcasecmp(ext, extensions[i]))
                {
                    keep = true;
                    break;
                }
            }
            if (!keep)
                continue;
        }
        u32 length = strlen(info.fname) + 1;
        if (_count >= kMaxEntries || _poolUsed + length > kPoolSize)
        {
            _truncated = true;
            break;
        }
        DirEntry& entry = _entries[_count++];
        entry.nameOffset = _poolUsed;
        entry.size = (u32)info.fsize;
        entry.dir = isDir;
        entry.marked = false;
        memcpy(_pool + _poolUsed, info.fname, length);
        _poolUsed += length;
    }
    f_closedir(&dir);

    sSortList = this;
    qsort(_entries, _count, sizeof(DirEntry), compareEntries);
    return true;
}

bool DirList::LoadLines(const char* file, const char* prefix, const char* skip)
{
    _count = 0;
    _poolUsed = 0;
    _truncated = false;
    if (!_entries || !_pool)
        return false;
    FIL fil;
    if (f_open(&fil, file, FA_READ) != FR_OK)
        return false;
    static char sChunk[1024];
    char line[FILE_PATH_MAX];
    int lineLength = 0;
    int prefixLength = strlen(prefix);
    int skipLength = skip ? strlen(skip) : 0;
    bool done = false;
    while (!done)
    {
        UINT got = 0;
        if (f_read(&fil, sChunk, sizeof(sChunk), &got) != FR_OK)
            break;
        if (got < sizeof(sChunk))
            done = true;
        for (UINT i = 0; i <= got; i++)
        {
            bool end = i == got ? done : (sChunk[i] == '\n' || sChunk[i] == '\r');
            if (i == got && !done)
                break;
            if (!end)
            {
                if (lineLength < (int)sizeof(line) - 1)
                    line[lineLength++] = sChunk[i];
                continue;
            }
            line[lineLength] = 0;
            bool keep = lineLength > 0 && line[0] == '/'
                && !(skipLength && !strncasecmp(line, skip, skipLength));
            u32 length = prefixLength + lineLength + 1;
            if (keep)
            {
                if (_count >= kMaxEntries || _poolUsed + length > kPoolSize)
                {
                    _truncated = true;
                    done = true;
                    break;
                }
                DirEntry& entry = _entries[_count++];
                entry.nameOffset = _poolUsed;
                entry.size = 0;
                entry.dir = false;
                entry.marked = false;
                memcpy(_pool + _poolUsed, prefix, prefixLength);
                memcpy(_pool + _poolUsed + prefixLength, line, lineLength + 1);
                _poolUsed += length;
            }
            lineLength = 0;
        }
    }
    f_close(&fil);
    return true;
}

void DirList::Remove(int i)
{
    if (i < 0 || i >= _count)
        return;
    memmove(&_entries[i], &_entries[i + 1], (_count - i - 1) * sizeof(DirEntry));
    _count--;
}

int DirList::MarkedCount() const
{
    int count = 0;
    for (int i = 0; i < _count; i++)
        count += _entries[i].marked;
    return count;
}

void DirList::ClearMarks()
{
    for (int i = 0; i < _count; i++)
        _entries[i].marked = false;
}

int DirList::Find(const char* name) const
{
    for (int i = 0; i < _count; i++)
        if (!strcmp(Name(i), name))
            return i;
    return -1;
}

// ---------------------------------------------------------------------------
// Copy and delete

#define COPY_BUFFER_SIZE (64 * 1024)

static u8* sCopyBuffer = nullptr;
static u8* sVerifyBuffer = nullptr;

static bool ensureBuffers()
{
    if (!sCopyBuffer)
        sCopyBuffer = (u8*)memalign(32, COPY_BUFFER_SIZE);
    if (!sVerifyBuffer)
        sVerifyBuffer = (u8*)memalign(32, COPY_BUFFER_SIZE);
    return sCopyBuffer && sVerifyBuffer;
}

static bool isGbaVolume(const char* path)
{
    return !strncmp(path, "gba:", 4);
}

// What f_stat says, without a FILINFO (about 800 bytes) on the stack: the
// copy and the delete call themselves for every folder level, and the stack
// is small.
struct StatResult
{
    bool found;
    u8 attrib;
    WORD date, time;
};

static StatResult statPath(const char* path)
{
    static FILINFO sInfo;
    StatResult result = {};
    if (f_stat(path, &sInfo) == FR_OK)
    {
        result.found = true;
        result.attrib = sInfo.fattrib;
        result.date = sInfo.fdate;
        result.time = sInfo.ftime;
    }
    return result;
}

static void setDate(const char* path, WORD date, WORD time)
{
    static FILINFO sDate;
    sDate.fdate = date;
    sDate.ftime = time;
    f_utime(path, &sDate);
}

FileResult fileOps_copyFile(const char* source, const char* target, IFileProgress* progress,
    int item, int items)
{
    if (!ensureBuffers())
        return FileResult::ReadError;
    StatResult sourceInfo = statPath(source);
    if (!sourceInfo.found)
        return FileResult::NotFound;

    FIL in, out;
    if (f_open(&in, source, FA_READ) != FR_OK)
        return FileResult::ReadError;
    if (f_open(&out, target, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK)
    {
        f_close(&in);
        return FileResult::WriteError;
    }

    const char* name = path_name(source);
    u32 total = (u32)f_size(&in);
    u32 done = 0;
    u32 sum = 0;
    FileResult result = FileResult::Ok;
    while (result == FileResult::Ok && done < total)
    {
        if (progress && !progress->Progress(name, done, total, item, items))
        {
            result = FileResult::Cancelled;
            break;
        }
        UINT chunk = total - done > COPY_BUFFER_SIZE ? COPY_BUFFER_SIZE : total - done;
        UINT got = 0;
        if (f_read(&in, sCopyBuffer, chunk, &got) != FR_OK || got != chunk)
        {
            result = FileResult::ReadError;
            break;
        }
        for (UINT i = 0; i < chunk; i++)
            sum = sum * 31 + sCopyBuffer[i];
        UINT put = 0;
        FRESULT res = f_write(&out, sCopyBuffer, chunk, &put);
        if (res != FR_OK)
        {
            // the GBA card's own write check fails as a disk error
            result = isGbaVolume(target) && res == FR_DISK_ERR
                ? FileResult::VerifyError : FileResult::WriteError;
            break;
        }
        if (put != chunk)
        {
            result = FileResult::NoSpace;
            break;
        }
        done += chunk;
    }
    f_close(&in);
    if (f_close(&out) != FR_OK && result == FileResult::Ok)
        result = FileResult::WriteError;

    // The GBA card checks each sector as it is written; the DS card's driver
    // doesn't, so the file is read back here.
    if (result == FileResult::Ok && !isGbaVolume(target))
    {
        u32 check = 0;
        u32 read = 0;
        if (f_open(&out, target, FA_READ) != FR_OK)
            result = FileResult::VerifyError;
        else
        {
            while (read < total)
            {
                UINT chunk = total - read > COPY_BUFFER_SIZE ? COPY_BUFFER_SIZE : total - read;
                UINT got = 0;
                if (f_read(&out, sVerifyBuffer, chunk, &got) != FR_OK || got != chunk)
                    break;
                for (UINT i = 0; i < chunk; i++)
                    check = check * 31 + sVerifyBuffer[i];
                read += chunk;
            }
            if (read != total || check != sum || f_size(&out) != total)
                result = FileResult::VerifyError;
            f_close(&out);
        }
    }

    if (result != FileResult::Ok)
    {
        f_unlink(target); // no half files
        return result;
    }
    // the copy keeps the original's date
    setDate(target, sourceInfo.date, sourceInfo.time);
    if (progress)
        progress->Progress(name, total, total, item, items);
    return FileResult::Ok;
}

static FileResult copyFolder(const char* source, const char* target, const StatResult& info,
    IFileProgress& progress, int item, int items);

static FileResult copyInto(const char* source, const char* targetDir, IFileProgress& progress,
    int item, int items)
{
    StatResult info = statPath(source);
    if (!info.found)
        return FileResult::NotFound;
    char* target = (char*)malloc(FILE_PATH_MAX);
    if (!target)
        return FileResult::ReadError;
    path_join(target, FILE_PATH_MAX, targetDir, path_name(source));
    bool isDir = (info.attrib & AM_DIR) != 0;

    FileResult result = FileResult::Ok;
    bool skip = false;
    StatResult existing = statPath(target);
    if (existing.found)
    {
        bool existingDir = (existing.attrib & AM_DIR) != 0;
        if (existingDir != isDir)
            result = FileResult::Exists; // a file and a folder of the same name
        else if (!isDir)
        {
            FileConflict answer = progress.Conflict(target, false);
            if (answer == FileConflict::Skip)
                skip = true;
            else if (answer == FileConflict::Cancel)
                result = FileResult::Cancelled;
        }
    }

    if (result == FileResult::Ok && !skip)
    {
        result = isDir ? copyFolder(source, target, info, progress, item, items)
            : fileOps_copyFile(source, target, &progress, item, items);
    }
    free(target);
    return result;
}

static FileResult copyFolder(const char* source, const char* target, const StatResult& info,
    IFileProgress& progress, int item, int items)
{

    // a folder: made (or merged into), then everything in it (read straight
    // from the folder: no list, so no limit on how many)
    if (f_mkdir(target) != FR_OK && !path_exists(target))
        return FileResult::WriteError;
    DIR dir;
    if (f_opendir(&dir, source) != FR_OK)
        return FileResult::ReadError;
    FileResult result = FileResult::Ok;
    FILINFO* child = (FILINFO*)malloc(sizeof(FILINFO));
    char* childPath = (char*)malloc(FILE_PATH_MAX);
    if (!child || !childPath)
        result = FileResult::ReadError;
    while (result == FileResult::Ok)
    {
        if (f_readdir(&dir, child) != FR_OK)
        {
            result = FileResult::ReadError;
            break;
        }
        if (!child->fname[0])
            break;
        path_join(childPath, FILE_PATH_MAX, source, child->fname);
        result = copyInto(childPath, target, progress, item, items);
    }
    f_closedir(&dir);
    free(child);
    free(childPath);
    if (result == FileResult::Ok)
    {
        setDate(target, info.date, info.time);
    }
    return result;
}

FileResult fileOps_copy(const char* source, const char* targetDir, IFileProgress& progress,
    int item, int items)
{
    // a folder into itself (same card) would never end
    int length = strlen(source);
    if (!strncmp(targetDir, source, length) && (targetDir[length] == 0 || targetDir[length] == '/'))
        return FileResult::Exists;
    return copyInto(source, targetDir, progress, item, items);
}

DeleteError gDeleteError;

static FileResult deleteFailed(int step, FRESULT res, FileResult result)
{
    gDeleteError.step = step;
    gDeleteError.fresult = res;
    return result;
}

FileResult fileOps_delete(const char* path, IFileProgress& progress, int item, int items)
{
    static FILINFO sInfo;
    FRESULT res = f_stat(path, &sInfo);
    if (res != FR_OK)
        return deleteFailed(DEL_STAT, res, FileResult::NotFound);
    BYTE attrib = sInfo.fattrib;
    gDeleteError.attrib = attrib;
    if (!progress.Progress(path_name(path), 0, 1, item, items))
        return FileResult::Cancelled;
    if (attrib & AM_RDO)
    {
        res = f_chmod(path, 0, AM_RDO);
        if (res != FR_OK)
            return deleteFailed(DEL_CHMOD, res, FileResult::WriteError);
    }
    if (attrib & AM_DIR)
    {
        // the first entry, again and again, until the folder is empty: a
        // folder isn't read on while things in it are deleted
        FILINFO* child = (FILINFO*)malloc(sizeof(FILINFO));
        char* childPath = (char*)malloc(FILE_PATH_MAX);
        FileResult result = child && childPath ? FileResult::Ok : FileResult::ReadError;
        while (result == FileResult::Ok)
        {
            DIR dir;
            res = f_opendir(&dir, path);
            if (res != FR_OK)
            {
                result = deleteFailed(DEL_OPENDIR, res, FileResult::ReadError);
                break;
            }
            res = f_readdir(&dir, child);
            f_closedir(&dir);
            if (res != FR_OK)
            {
                result = deleteFailed(DEL_READDIR, res, FileResult::ReadError);
                break;
            }
            if (!child->fname[0])
                break;
            path_join(childPath, FILE_PATH_MAX, path, child->fname);
            result = fileOps_delete(childPath, progress, item, items);
        }
        free(child);
        free(childPath);
        if (result != FileResult::Ok)
            return result;
    }
    res = f_unlink(path);
    if (res != FR_OK)
        return deleteFailed(DEL_UNLINK, res, FileResult::WriteError);
    // and it must really be gone (read from the card again)
    res = f_stat(path, &sInfo);
    if (res != FR_NO_FILE)
        return deleteFailed(DEL_STILL_THERE, res, FileResult::VerifyError);
    gDeleteError = {};
    return FileResult::Ok;
}

// ---------------------------------------------------------------------------
// Properties, rename, new folder and move

bool fileOps_stat(const char* path, FileStat& stat)
{
    static FILINFO sInfo;
    stat = FileStat();
    // a volume's root has no entry of its own
    const char* colon = strchr(path, ':');
    const char* rest = colon ? colon + 1 : path;
    if (rest[0] == 0 || (rest[0] == '/' && rest[1] == 0))
    {
        stat.found = true;
        stat.isDir = true;
        return true;
    }
    if (f_stat(path, &sInfo) != FR_OK)
        return false;
    stat.found = true;
    stat.isDir = (sInfo.fattrib & AM_DIR) != 0;
    stat.readOnly = (sInfo.fattrib & AM_RDO) != 0;
    stat.hidden = (sInfo.fattrib & AM_HID) != 0;
    stat.system = (sInfo.fattrib & AM_SYS) != 0;
    stat.archive = (sInfo.fattrib & AM_ARC) != 0;
    stat.size = stat.isDir ? 0 : (u64)sInfo.fsize;
    stat.year = 1980 + (sInfo.fdate >> 9);
    stat.month = (sInfo.fdate >> 5) & 15;
    stat.day = sInfo.fdate & 31;
    stat.hour = sInfo.ftime >> 11;
    stat.minute = (sInfo.ftime >> 5) & 63;
    stat.second = (sInfo.ftime & 31) * 2;
    return true;
}

bool fileOps_measure(const char* path, FolderTotals& totals, IFileProgress* progress)
{
    // everything this level needs is on the heap, so the folders can go as deep as they like
    DIR* dir = (DIR*)malloc(sizeof(DIR));
    FILINFO* child = (FILINFO*)malloc(sizeof(FILINFO));
    char* childPath = (char*)malloc(FILE_PATH_MAX);
    bool ok = dir && child && childPath && f_opendir(dir, path) == FR_OK;
    if (ok)
    {
        while (true)
        {
            if (f_readdir(dir, child) != FR_OK || !child->fname[0])
                break;
            if (progress && !progress->Progress(child->fname, 0, 1, 0, 1))
            {
                ok = false;
                break;
            }
            if (child->fattrib & AM_DIR)
            {
                totals.folders++;
                path_join(childPath, FILE_PATH_MAX, path, child->fname);
                if (!fileOps_measure(childPath, totals, progress))
                {
                    ok = false;
                    break;
                }
            }
            else
            {
                totals.files++;
                totals.bytes += (u64)child->fsize;
            }
        }
        f_closedir(dir);
    }
    free(dir);
    free(child);
    free(childPath);
    return ok;
}

static void volumeOf(const char* path, char* volume, int size)
{
    const char* colon = strchr(path, ':');
    if (!colon || colon - path >= size - 1)
    {
        strcpy(volume, "fat");
        return;
    }
    int length = colon - path;
    for (int i = 0; i < length; i++)
    {
        char c = path[i];
        volume[i] = c >= 'A' && c <= 'Z' ? c + 32 : c;
    }
    volume[length] = 0;
}

bool fileOps_sameVolume(const char* a, const char* b)
{
    char va[8], vb[8];
    volumeOf(a, va, sizeof(va));
    volumeOf(b, vb, sizeof(vb));
    return strcmp(va, vb) == 0;
}

FileResult fileOps_rename(const char* path, const char* newName)
{
    if (!newName[0] || strchr(newName, '/') || !strcmp(newName, ".") || !strcmp(newName, ".."))
        return FileResult::WriteError;
    char* target = (char*)malloc(FILE_PATH_MAX);
    if (!target)
        return FileResult::WriteError;
    strncpy(target, path, FILE_PATH_MAX - 1);
    target[FILE_PATH_MAX - 1] = 0;
    FileResult result = FileResult::Ok;
    if (!path_up(target))
        result = FileResult::NotFound;
    else
    {
        path_join(target, FILE_PATH_MAX, target, newName);
        if (!strcmp(target, path))
            result = FileResult::Ok;
        else if (path_exists(target))
            result = FileResult::Exists;
        else if (f_rename(path, target) != FR_OK)
            result = FileResult::WriteError;
        else if (!path_exists(target) || path_exists(path))
            result = FileResult::VerifyError;
    }
    free(target);
    return result;
}

FileResult fileOps_makeDir(const char* dir, const char* name)
{
    if (!name[0] || strchr(name, '/'))
        return FileResult::WriteError;
    char* target = (char*)malloc(FILE_PATH_MAX);
    if (!target)
        return FileResult::WriteError;
    path_join(target, FILE_PATH_MAX, dir, name);
    FileResult result = FileResult::Ok;
    if (path_exists(target))
        result = FileResult::Exists;
    else if (f_mkdir(target) != FR_OK)
        result = FileResult::WriteError;
    else if (!path_exists(target))
        result = FileResult::VerifyError;
    free(target);
    return result;
}

FileResult fileOps_move(const char* source, const char* targetDir, IFileProgress& progress,
    int item, int items)
{
    // a folder into itself would never end
    int length = strlen(source);
    if (!strncmp(targetDir, source, length) && (targetDir[length] == 0 || targetDir[length] == '/'))
        return FileResult::Exists;
    if (!fileOps_sameVolume(source, targetDir))
    {
        FileResult result = fileOps_copy(source, targetDir, progress, item, items);
        if (result != FileResult::Ok)
            return result;
        // only a whole copy (every file was read back) lets the original go
        return fileOps_delete(source, progress, item, items);
    }
    char* target = (char*)malloc(FILE_PATH_MAX);
    if (!target)
        return FileResult::WriteError;
    path_join(target, FILE_PATH_MAX, targetDir, path_name(source));
    FileResult result = FileResult::Ok;
    if (!strcmp(target, source))
        result = FileResult::Ok; // already there
    else if (path_exists(target))
    {
        // a file may be replaced when the user says so; a folder never is
        FileStat existing, moving;
        fileOps_stat(target, existing);
        fileOps_stat(source, moving);
        if (existing.isDir || moving.isDir)
            result = FileResult::Exists;
        else
        {
            FileConflict answer = progress.Conflict(target, false);
            if (answer == FileConflict::Cancel)
                result = FileResult::Cancelled;
            else if (answer == FileConflict::Overwrite)
            {
                if (f_unlink(target) != FR_OK || f_rename(source, target) != FR_OK)
                    result = FileResult::WriteError;
            }
        }
    }
    else if (!progress.Progress(path_name(source), 0, 1, item, items))
        result = FileResult::Cancelled;
    else if (f_rename(source, target) != FR_OK)
        result = FileResult::WriteError;
    if (result == FileResult::Ok && strcmp(target, source) != 0 && fileOps_sameVolume(source, target)
        && path_exists(source) && !path_exists(target))
        result = FileResult::VerifyError;
    free(target);
    return result;
}

void fileOps_mkdirs(const char* path)
{
    char partial[FILE_PATH_MAX];
    int length = strlen(path);
    if (length >= (int)sizeof(partial))
        return;
    const char* root = strchr(path, ':');
    int start = root ? root - path + 2 : 1;
    for (int i = start; i <= length; i++)
    {
        if (path[i] == '/' || path[i] == 0)
        {
            memcpy(partial, path, i);
            partial[i] = 0;
            f_mkdir(partial);
        }
    }
}
