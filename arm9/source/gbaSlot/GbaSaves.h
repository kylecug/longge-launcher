#pragma once
#include "common.h"

/// @brief What the save backup did.
struct GbaSaveBackupResult
{
    int files = 0;      // backups written
    bool error = false; // something could not be read or written
};

/// @brief Before a game starts: copies its save file from the Supercard's SD
///        card to the DS card, under /_pico/longge/saves/<game>/<date time>.sav,
///        keeping the newest 10. When the firmware still has an unsaved game in
///        the cart's SRAM (its pending-save.txt), that SRAM is copied too
///        ("<date time> sram.sav"): the firmware only writes it to the SD card
///        at its next start.
/// @param gamePath The game, "gba:/...". "gba:" must be mounted.
GbaSaveBackupResult gbaSaves_backup(const char* gamePath);

/// @brief The SD card path of a game's save, as the firmware works it out
///        (its save_path_policy in /.superfw/settings.txt).
void gbaSaves_savePath(const char* gamePath, char* savePath, int size);

#define GBA_SAVE_BACKUP_DIR "fat:/_pico/longge/saves"

/// @brief "YYYY-MM-DD HHMMSS" from the NDS clock (sorts by time).
void gbaSaves_timeStamp(char* dst, int size);

/// @brief Deletes the oldest files of a folder (by name) until keep are left.
void gbaSaves_prune(const char* dir, int keep);
