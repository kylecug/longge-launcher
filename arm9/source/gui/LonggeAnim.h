#pragma once

/// @brief The Longge logo animation from the Longge SuperFW firmware (longge-sc): an ink
///        dragon swims in, "longge." appears and a red line is drawn under it. It is drawn
///        on the top screen with sub background 1, 4 bits per pixel, in sub VRAM C.
///
///        Boot: Begin, then Play, once, before the browser starts. The last frame stays as
///        the boot page, squeezed into the first 12 KB of VRAM C where the browser's own
///        use of that memory starts after.
///
///        Idle: PlayIdle before the screen saver darkens the screens. It borrows the VRAM
///        and the registers of the top screen and EndIdle puts them back, once the screens
///        are dark.
class LonggeAnim
{
public:
    /// @brief Whether the assets in the binary are usable.
    static bool IsAvailable();

    /// @brief Sets up the top screen for the boot animation (white page, engine routing).
    /// @return false when it cannot be shown; the caller then shows the plain boot page.
    static bool Begin();

    /// @brief Plays the animation with the boot sound. A key pressed meanwhile jumps to the
    ///        last frame. Leaves the last frame on the screen in the boot page's form.
    /// @return false when the last frame did not fit the boot page and the caller has to
    ///         show the plain boot page instead.
    static bool Play();

    /// @brief A function called once after every frame the boot animation waits for: work the
    ///        start-up can do meanwhile, a little at a time. Cleared (null) when Play returns.
    static void SetFrameHook(void (*hook)()) { sFrameHook = hook; }

    /// @brief Plays the animation with the sleep sound over the browser's top screen.
    /// @return true when a key pressed during it ended it early. The screen is then back as
    ///         it was; otherwise the animation stays on screen until EndIdle.
    static bool PlayIdle(bool sound);

    /// @brief Puts the top screen back as PlayIdle found it. Does nothing without a PlayIdle.
    static void EndIdle();

    static bool IsIdleActive() { return sIdleActive; }

private:
    static inline bool sIdleActive = false;

public:
    static inline void (*sFrameHook)() = nullptr;
};
