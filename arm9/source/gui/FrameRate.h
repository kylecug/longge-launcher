#pragma once
#include "common.h"

/// @brief The experimental 75 Hz screen mode, and the frame counts that follow it.
///
/// The DS draws 263 lines a frame, 192 of them on screen. Writing VCOUNT moves the
/// line counter, so a frame made shorter in its blank lines comes round sooner: the
/// WonderSwan emulators for the DS run their screens near 75 Hz this way. This does
/// it in two jumps a frame, both in the blank part:
///
/// - At line 202 it moves to 211, the range Nintendo's own SDK lets games use.
/// - At line 216, once the 3D engine has begun the next frame's picture at 215, it
///   moves to 260. Jumping over 215 instead, as the WonderSwan emulators do, would
///   leave the 3D picture undrawn, and this launcher draws its lists in 3D.
///
/// That takes 53 of the 263 lines away: 210 lines at 59.83 Hz's line rate is about
/// 74.9 frames a second. Nintendo calls changing the line count outside its SDK's
/// range unsupported, so this is off unless asked for, and holding SELECT while the
/// launcher starts turns it off again (see App).
///
/// Everything that counts frames for time (animations, key repeat, how long a toast
/// stays) asks Frames() for its count, so it lasts as long at 75 Hz as at 60.
class FrameRate
{
public:
    /// @brief What the vcount irq should do after VCountIrq() has looked at it.
    enum class IrqResult
    {
        /// The match was not this class's: run the palette walk as usual.
        NotMine,
        /// One of the jumps was done and another is still to come: nothing else to do.
        Handled,
        /// The last jump was done: now run what the vblank irq left for this point
        /// (the palette walk's first step), which also sets the next match.
        SkipDone
    };

    /// @brief Turns the mode on or off from the next vblank on, as the player just chose.
    static void SetEnabled(bool enabled)
    {
        sHeldOff = false;
        sRequested = enabled;
    }

    /// @brief Call once at boot: SELECT held while the launcher starts keeps the mode
    ///        off until the player turns it on again, whatever the saved setting says.
    static void CheckBootKeys();

    /// @brief Applies the saved setting, unless SELECT was held at boot.
    static void ApplySavedSetting(bool enabled) { sRequested = enabled && !sHeldOff; }
    static bool IsEnabled() { return sRequested; }

    /// @brief How many frames at the current rate last as long as frames60 at 60 Hz.
    static u32 Frames(u32 frames60)
    {
        return sActive ? (frames60 * 5 + 2) / 4 : frames60;
    }

    /// @brief How many lines of real time are left from line until endLine, a line in
    ///        the blank part. At 75 Hz the first jump takes lines 202 to 210 out of that
    ///        time, so a copy sized by the plain difference would run past endLine.
    ///        Returns 0 outside the blank part, as on the lines a jump has wrapped to.
    static int BlankLinesLeft(int line, int endLine);

    /// @brief Call first in the vblank irq. Returns true when the jumps were set up for
    ///        this frame: then the vcount match is this class's until VCountIrq() returns
    ///        SkipDone, so whatever would set it now (the palette walk) waits until then.
    static bool VBlankIrq();

    /// @brief Call in the vblank irq instead of VBlankIrq() for a frame that must keep
    ///        its full 263 lines, such as while a screenshot holds the vcount irq.
    static void SkipFrame() { sPhase = 0; }

    /// @brief Call first in the vcount irq.
    static IrqResult VCountIrq();

private:
    static inline bool sHeldOff = false;
    static inline volatile bool sRequested = false;
    /// The mode the current frame runs in, taken from sRequested at vblank.
    static inline volatile bool sActive = false;
    static inline volatile u8 sPhase = 0;
};
