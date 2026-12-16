#pragma once
#include "common.h"
#include <vector>

/// @brief A game kept in the Supercard's NOR flash, as the firmware's table lists it.
struct GbaNorGame
{
    /// @brief The file name the game was written with, UTF-8.
    char name[256];
    u32 gameCode = 0;
    u8 version = 0;
    /// @brief Flash blocks (4 MiB each) the game takes.
    u8 blocks = 0;
};

/// @brief Reads the table of NOR games of a Longge SC / SuperFW cart in the GBA slot. Reading
///        only: nothing is written to the flash, and starting a game is the firmware's job
///        (the launcher names it in the handoff block).
class GbaNor
{
public:
    /// @brief Fills \p games from the newest valid table.
    /// @return 0 for a table (maybe empty), -1 when no SuperFW cart answers, -2 when the
    ///         flash has no table (a cart without NOR games), -3 when the table's checksum is wrong.
    static int Load(std::vector<GbaNorGame>& games);
};
