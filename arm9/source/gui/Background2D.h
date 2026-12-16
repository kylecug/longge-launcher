#pragma once

/// @brief The colors of the 2D bottom background (see Render2D), changed line
///        by line: an hblank dma writes 16 colors of a table into background
///        palette 15 before each line, so the 16 color pattern tiles show a
///        gradient down the screen, the way the 3D background shaded them.
namespace Background2D
{
    /// @brief Lines of the table: the 192 of the screen and one for the dma
    ///        to read past the last.
    constexpr int kTableLines = 193;

    /// @brief The table in use, 16 colors a line, or null for none. Main
    ///        memory, flushed from the cache, since a dma reads it.
    inline const u16* volatile sTable = nullptr;
    /// @brief The same colors rounded the other way (see Render2D::DitherChannel), used on the
    ///        frames the first table is not: null for a plain table.
    inline const u16* volatile sTableAlt = nullptr;

    /// @brief Counts the vblanks, so a table is only written again once the
    ///        dma has let go of it.
    inline volatile u32 sVBlankCount = 0;

    /// @brief Starts the frame's dma; called first thing in the vblank irq, so
    ///        a frame the main loop misses still gets its colors.
    void VBlankIrq();
}
