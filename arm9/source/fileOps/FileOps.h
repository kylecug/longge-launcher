#pragma once
#include "common.h"
#include "fat/ff.h"

/// @brief Paths are full FatFs paths with the volume: "fat:/..." is the DS card,
///        "gba:/..." the Supercard's own SD card.
#define FILE_PATH_MAX 300

struct DirEntry
{
    u32 nameOffset; // into the list's name pool
    u32 size;
    bool dir;
    bool marked;
};

/// @brief One folder, folders first, then files, sorted by name (case and
///        numbers in natural order).
class DirList
{
public:
    DirList();
    ~DirList();

    /// @brief Reads the folder. With a filter, only folders and the files whose
    ///        extension is in the list ("gba", "gb", ...) are kept.
    /// @return false when the folder can't be read.
    bool Load(const char* path, const char* const* extensions = nullptr, bool showHidden = false);

    int Count() const { return _count; }
    const DirEntry& At(int i) const { return _entries[i]; }
    DirEntry& At(int i) { return _entries[i]; }
    const char* Name(int i) const { return _pool + _entries[i].nameOffset; }
    int MarkedCount() const;
    void ClearMarks();
    /// @brief The entry with this name, -1 when none.
    int Find(const char* name) const;
    bool Truncated() const { return _truncated; }
    /// @brief Reads a list of paths, one a line (the firmware's recent games
    ///        and favourites), each put after the prefix ("gba:"). Lines that
    ///        start with skip (any case) are left out.
    bool LoadLines(const char* file, const char* prefix, const char* skip);
    /// @brief Removes an entry (its name stays in the pool).
    void Remove(int i);

private:
    static constexpr int kMaxEntries = 1024;
    static constexpr int kPoolSize = 96 * 1024;
    DirEntry* _entries;
    char* _pool;
    int _count = 0;
    u32 _poolUsed = 0;
    bool _truncated = false;
};

/// @brief "a/b" + "c" -> "a/b/c", cut to fit.
void path_join(char* dst, int dstSize, const char* dir, const char* name);
/// @brief The parent folder in place: "gba:/a/b" -> "gba:/a", "gba:/a" -> "gba:/".
/// @return false at the root.
bool path_up(char* path);
/// @brief The last part of the path.
const char* path_name(const char* path);
/// @brief The extension without the dot, or "" .
const char* path_ext(const char* path);
/// @brief Natural order, case does not matter ("2" before "10").
int path_compare(const char* a, const char* b);
/// @brief Whether the path names something that exists.
bool path_exists(const char* path);

/// @brief What a copy asks when the target already exists.
enum class FileConflict { Overwrite, Skip, Cancel };

/// @brief Hooks a long operation calls back.
class IFileProgress
{
public:
    virtual ~IFileProgress() = default;
    /// @brief bytes done of total for the current file, item of the items.
    /// @return false to stop.
    virtual bool Progress(const char* name, u32 done, u32 total, int item, int items) = 0;
    virtual FileConflict Conflict(const char* targetPath, bool isDir) = 0;
};

enum class FileResult
{
    Ok,
    Cancelled,
    ReadError,
    WriteError,
    VerifyError, // what was written reads back different
    NoSpace,
    NotFound,
    Exists
};

/// @brief Copies a file or a whole folder into the folder targetDir. Every
///        file written is read back and compared.
FileResult fileOps_copy(const char* source, const char* targetDir, IFileProgress& progress,
    int item, int items);

/// @brief Deletes a file or a whole folder, and checks it is gone.
FileResult fileOps_delete(const char* path, IFileProgress& progress, int item, int items);

/// @brief Where the last delete stopped: its step and what FatFs said, for
///        the message (and a photo of it).
enum DeleteStep
{
    DEL_OK, DEL_STAT, DEL_CHMOD, DEL_OPENDIR, DEL_READDIR, DEL_UNLINK,
    DEL_STILL_THERE
};
struct DeleteError
{
    int step;       // DeleteStep
    int fresult;    // FRESULT of that step
    int attrib;     // the entry's attributes when it was found
};
extern DeleteError gDeleteError;

/// @brief Copies one file to an exact target path (made or overwritten),
///        with the read back. For the save backups.
FileResult fileOps_copyFile(const char* source, const char* target, IFileProgress* progress,
    int item, int items);

/// @brief What a file or folder is, for the properties panel.
struct FileStat
{
    bool found = false;
    bool isDir = false;
    bool readOnly = false;
    bool hidden = false;
    bool system = false;
    bool archive = false;
    u64 size = 0;               // a file's bytes, 0 for a folder
    int year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0;
};

/// @brief Reads the attributes, size and date of a path.
bool fileOps_stat(const char* path, FileStat& stat);

/// @brief What is inside a folder, all levels.
struct FolderTotals
{
    u32 files = 0;
    u32 folders = 0;
    u64 bytes = 0;
};

/// @brief Counts what a folder holds. Stops early (false) when progress says so.
bool fileOps_measure(const char* path, FolderTotals& totals, IFileProgress* progress);

/// @brief Whether both paths are on the same volume ("fat:", "gba:", ...; no volume is "fat:").
bool fileOps_sameVolume(const char* a, const char* b);

/// @brief Gives a file or folder a new name in its own folder. Exists when the name is taken.
FileResult fileOps_rename(const char* path, const char* newName);

/// @brief Makes a folder called name inside dir. Exists when the name is taken.
FileResult fileOps_makeDir(const char* dir, const char* name);

/// @brief Moves a file or a whole folder into the folder targetDir: a rename on the same
///        volume, else a copy (read back) and then the delete of the original, which only
///        happens when the copy was whole.
FileResult fileOps_move(const char* source, const char* targetDir, IFileProgress& progress,
    int item, int items);

/// @brief Makes every folder of the path.
void fileOps_mkdirs(const char* path);
