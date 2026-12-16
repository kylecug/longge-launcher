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

/// @brief How much of what was written reads back (halfwords).
struct GbaHandoffResult
{
    u32 handoff = 0;
    u32 canary[3] = {};
    u16 first = 0; // the block's first halfword as read back
    u16 probe[4] = {}; // the same, read with the slot's PHI clock off, 4, 8 and 16 MHz

    bool Ok() const
    {
        return handoff == sizeof(t_lg_handoff) / 2 && canary[0] == LGH_CANARY_HW
            && canary[1] == LGH_CANARY_HW && canary[2] == LGH_CANARY_HW;
    }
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

    /// @brief Writes the handoff block and the three test blocks into the
    ///        Supercard SDRAM and reads them back. Leaves the card in flash
    ///        mode, as the GBA BIOS needs it to boot. Only call when Detect()
    ///        said superFw.
    static GbaHandoffResult WriteHandoff(const t_lg_handoff& handoff, u16 seed);

    /// @brief Reads the blocks WriteHandoff wrote again (right before the switch).
    static GbaHandoffResult RecheckHandoff(const t_lg_handoff& handoff, u16 seed);
};
