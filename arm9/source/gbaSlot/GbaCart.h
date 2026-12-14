#pragma once
#include "longgeHandoff.h"

/// @brief What the cart in the GBA slot says about itself.
struct GbaCartInfo
{
    /// @brief Whether a cart with a valid GBA header answers.
    bool present = false;
    /// @brief Header title, up to 12 characters.
    char title[13] = {};
    /// @brief Header game code, 4 characters.
    char gameCode[5] = {};
    /// @brief Whether it runs SuperFW (and so takes the handoff block).
    bool superFw = false;
    /// @brief Longge SC version (62 for v0.62), 0 when it is plain SuperFW.
    u16 longgeVersion = 0;
};

class GbaCart
{
public:
    /// @brief Takes the GBA slot for the ARM9 with timings the Supercard copes with.
    static void ClaimSlot();

    /// @brief Hands the GBA slot to the ARM7, which owns it in GBA mode.
    static void ReleaseSlot();

    /// @brief Reads the cart header. Only reads: nothing is written to the cart.
    static GbaCartInfo Detect();

    /// @brief Writes the handoff block into the Supercard SDRAM and reads it back.
    ///        Leaves the card in flash mode, as the GBA BIOS needs it to boot.
    ///        Only call when Detect() said superFw.
    /// @return Whether the block reads back the same.
    static bool WriteHandoff(const t_lg_handoff& handoff);
};
