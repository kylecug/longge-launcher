#pragma once

/// @brief Copies of a game's save, made before every launch and kept in
///        /_pico/backups as "<save file name>.<YYYYMMDD-HHMM>.bak". The newest
///        kKeep are kept per save file; a launch whose save is the same as the
///        newest copy makes none. A restore first keeps the save it replaces as a
///        copy too, so picking the wrong one can be undone.
///        Every function reads and writes the card, so call them on the io thread
///        or where the browser already does (the menu's checks).
namespace SaveBackup
{
    constexpr u32 kKeep = 3;
    constexpr u32 kStampLength = 13; // "YYYYMMDD-HHMM"

    struct Entry
    {
        char stamp[kStampLength + 1];
        u32 size;
    };

    /// @brief Writes "YYYYMMDD-HHMM" from the console's clock.
    void FormatNowStamp(char* stamp);

    /// @brief Copies the save at savePath, when there is one with data, unless it
    ///        is the same as the newest copy. Drops copies past kKeep.
    /// @param savePath The save, a whole path.
    /// @param saveName The save's file name, which names its copies.
    /// @param stamp When, from FormatNowStamp.
    /// @return False only when a copy was due and failed.
    bool Backup(const char* savePath, const char* saveName, const char* stamp);

    /// @brief Lists the copies of saveName, the newest first.
    u32 List(const char* saveName, Entry* entries, u32 maxEntries);

    /// @brief Writes the copy made at stamp over the save at savePath, after
    ///        keeping the save it replaces as a copy made at nowStamp.
    bool Restore(const char* savePath, const char* saveName, const char* stamp, const char* nowStamp);
}
