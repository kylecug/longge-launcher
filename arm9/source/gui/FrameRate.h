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

    /// @brief 60 Hz plus the four faster rates: 62, 66, 70 and 75 Hz. On a DS Lite
    ///        the 75 Hz frame leaves the 3D engine too few lines to draw ahead of the
    ///        screen and the 3D layer breaks up; the levels between are there to find
    ///        out how far it can go.
    static constexpr int kLevelCount = 5;

    /// @brief Sets the rate from the next vblank on, as the player just chose.
    static void SetLevel(int level)
    {
        sHeldOff = false;
        sRequested = ClampLevel(level);
    }

    /// @brief Call once at boot: SELECT held while the launcher starts keeps the mode
    ///        off until the player turns it on again, whatever the saved setting says.
    static void CheckBootKeys();

    /// @brief Applies the saved setting, unless SELECT was held at boot.
    static void ApplySavedSetting(int level) { sRequested = sHeldOff ? 0 : ClampLevel(level); }
    static bool IsEnabled() { return sRequested != 0; }

    /// @brief Lines in a frame at the current rate (263 at 60 Hz).
    static u32 Lines() { return kLines[sActive]; }

    /// @brief How many frames at the current rate last as long as frames60 at 60 Hz.
    static u32 Frames(u32 frames60)
    {
        u32 lines = kLines[sActive];
        return (frames60 * 263 + lines / 2) / lines;
    }

    /// @brief How much a step made every frame must be, to move as fast as step60 does
    ///        at 60 Hz.
    static int PerFrame(int step60)
    {
        int lines = kLines[sActive];
        return (step60 * lines + 131) / 263;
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

    /// @brief Call once a frame, before the 3D swap, with whether that frame drew any
    ///        polygons. A jump made after the 3D engine has begun its picture throws the
    ///        3D layer out of line with the sprites (seen on a DS Lite from 66 Hz up), so
    ///        a frame with 3D on screen runs at 62 Hz at most, and only frames drawn all
    ///        in 2D (sprites and backgrounds) go faster. Such a frame also hides the 3D
    ///        layer, so nothing the 3D engine left behind shows.
    static void SetFrameUses3D(bool uses3D) { sFrameUses3D = uses3D; }

    /// @brief The rate the player chose (0 to 4), whether or not frames run at it.
    static int GetRequestedLevel() { return sRequested; }

    /// @brief Call in the vblank irq instead of VBlankIrq() for a frame that must keep
    ///        its full 263 lines, such as while a screenshot holds the vcount irq.
    static void SkipFrame() { sPhase = 0; }

    /// @brief Call first in the vcount irq.
    static IrqResult VCountIrq();

private:
    static int ClampLevel(int level) { return level < 0 || level >= kLevelCount ? 0 : level; }

    /// Lines a frame at each level: 59.83 Hz * 263 / lines gives 60, 62, 66, 70, 75 Hz.
    static constexpr u16 kLines[kLevelCount] = { 263, 254, 238, 225, 210 };
    /// Where the second jump, at line 216, goes to; 0: no second jump.
    static constexpr u16 kSecondTarget[kLevelCount] = { 0, 0, 232, 245, 260 };

    static inline bool sHeldOff = false;
    static inline volatile u8 sRequested = 0;
    /// The level the current frame runs at, taken from sRequested at vblank.
    static inline volatile u8 sActive = 0;
    static inline volatile u8 sPhase = 0;
    static inline volatile bool sFrameUses3D = true;
    static inline bool sBg0Hidden = false;

    /// The fastest level whose jumps all come before the 3D engine starts.
    static constexpr int kLevelLimit3D = 1;
};
