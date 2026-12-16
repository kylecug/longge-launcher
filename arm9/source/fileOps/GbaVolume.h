#pragma once
#include "common.h"

/// @brief The Supercard's own SD card in the GBA slot, as the "gba:" volume. The slot belongs to
///        the ARM9 while it is mounted; Unmount gives it back in flash mode, as the GBA BIOS
///        needs it to boot a game.
class GbaVolume
{
public:
    /// @brief Whether this console has a GBA slot and runs in a mode that can use it.
    static bool IsSupported();

    /// @brief Takes the slot, starts the card and mounts "gba:".
    /// @param error 0 on success; -1 no Supercard answered, 1..9 the scsd error, 100 + the FatFs error.
    /// @return Whether "gba:" can be used.
    static bool Mount(int& error);

    /// @brief Unmounts "gba:" and puts the cart back in flash mode.
    static void Unmount();

    static bool IsMounted() { return sMounted; }

    /// @brief What the error of Mount says, for a message.
    static const char* ErrorText(int error, bool chinese);

private:
    static inline bool sMounted = false;
};
