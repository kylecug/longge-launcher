#pragma once
#include "common.h"
#include "gui/font/nitroFont2.h"
#include "UiCanvas.h"

/// @brief The look and the machinery of the GBA slot pages: two pictures in
///        RAM (top and bottom screen) that reach the screens whole at the
///        vertical blank, one input state for every page, cached text, icons,
///        widgets, easing and short sounds.
///
///        Everything a page needs is on the bottom screen; the top screen only
///        shows helpers (cover, screenshots, the clock, descriptions), as some
///        consoles have no working top screen.

enum class UiIcon
{
    Game, Folder, Sliders, Gear, Power, Play, Star, Clock, List, Usb, Chip, Search,
    Upload, Download, Copy, Trash, Pencil, FolderPlus, Check, Back, Next, Sd, Cart, Screens,
    Sun, Frame, Info, Save, Warning, File, Image, Book, Home, Restore, Close, SelectAll,
    Count
};

namespace ui
{
    namespace key
    {
        constexpr u16 A = 1 << 0, B = 1 << 1, Select = 1 << 2, Start = 1 << 3;
        constexpr u16 Right = 1 << 4, Left = 1 << 5, Up = 1 << 6, Down = 1 << 7;
        constexpr u16 R = 1 << 8, L = 1 << 9, X = 1 << 10, Y = 1 << 11;
    }

    // ---- layout of the bottom screen
    constexpr int STATUS_H = 20;  // the status bar on top
    constexpr int HINT_Y = 170;   // the hint bar at the bottom
    constexpr int HINT_H = 22;
    constexpr int CONTENT_Y = STATUS_H;
    constexpr int CONTENT_H = HINT_Y - STATUS_H;

    struct Theme
    {
        u16 bgTop, bgBottom;   // the page's gradient
        u16 surface;           // cards, rows
        u16 surfaceHi;         // a raised card
        u16 line;              // separators, outlines
        u16 text, text2, text3;
        u16 accent;            // the DS favourite colour, made readable
        u16 accentDeep;        // a darker accent for fills
        u16 onAccent;          // text on an accent fill
        u16 danger, warn, good;
    };
    extern Theme gTheme;

    enum class Font { Body, Title, Small };
    enum class Align { Left, Center, Right };

    struct Input
    {
        u16 held;
        u16 pressed;
        u16 repeat;    // pressed, plus held directions, L and R repeating
        bool touching;
        bool penDown;  // the pen just went down (debounced)
        bool penUp;    // the pen was just lifted (debounced)
        int x, y;      // where the pen is, or was last
        int downX, downY;
        int heldFrames; // frames the pen or the direction has been held
    };

    enum class Sfx { Move, Select, Back, Error, Toggle, Tab, Launch, Open };

    // ---- setup
    void Init(const nft2_header_t* body, const nft2_header_t* title, const nft2_header_t* small,
        u16 accent, bool chinese);
    /// @brief Takes the colours of the launcher's classic theme (fg, bg, ft, hi, hiBlend, sh as the theme table has them)
    ///        for the pages and dialogs. After Init.
    void UseColors(u16 fg, u16 bg, u16 ft, u16 hi, u16 hiBlend, u16 sh);
    /// @brief The page picture of each screen, drawn into and then shown by Frame().
    UiCanvas& Top();
    UiCanvas& Bottom();
    /// @brief A spare picture (the page behind a dialog, a transition).
    UiCanvas& Scratch();
    bool Chinese();
    const char* T(const char* en, const char* zh);

    // ---- frames
    /// @brief Waits for the vertical blank, shows what was drawn since the
    ///        last frame (only the screens and rows that changed), reads the
    ///        input. Call once a frame.
    void Frame();
    /// @brief Shows what was drawn now (inside a long operation), without input.
    void Present();
    /// @brief Reads the input without waiting (inside a long operation).
    void Poll();
    /// @brief The bottom page comes in: from a little to the side (dir -1
    ///        left, 1 right, 0 none) and from dark, over the next frames.
    void Transition(int dir);
    void Invalidate(bool top, int y = 0, int h = 192);
    u32 FrameCount();
    /// @brief Fades both screens in or out over a few frames (0 black, 16 full).
    void FadeTo(int level, int frames = 8);
    void SetBrightness(int level);

    // ---- input
    const Input& In();
    bool Pressed(u16 key);
    bool Repeat(u16 key);
    /// @brief Takes the keys and the pen as they are now: a key still down from
    ///        the press that opened a page is no new press there.
    void SyncInput();
    bool Tapped(int x, int y, int w, int h); // the pen went down inside
    bool HitTest(int px, int py, int x, int y, int w, int h);

    // ---- sounds
    void Play(Sfx sfx);
    void SetSounds(bool on);
    bool Sounds();

    // ---- easing: values in 1/16 pixel
    int Ease(int current, int target, int speed = 3);
    inline int Px(int v16) { return (v16 + 8) >> 4; }

    // ---- text
    int TextWidth(Font font, const char* utf8);
    int LineHeight(Font font);
    /// @brief Text cut with "…" at the end when wider than maxWidth.
    void Text(UiCanvas& c, Font font, int x, int y, const char* utf8, u16 color,
        int maxWidth = 256, Align align = Align::Left, int alpha = 32);
    /// @brief Text cut with "…" at the front (paths).
    void TextTail(UiCanvas& c, Font font, int x, int y, const char* utf8, u16 color, int maxWidth);
    /// @brief Splits text into lines of at most width pixels; returns the count.
    int Wrap(Font font, const char* utf8, char (*lines)[128], int maxLines, int width);
    /// @brief Throws the cached text away (after many different strings).
    void FlushTextCache();

    // ---- icons and digits
    void Icon(UiCanvas& c, UiIcon icon, int size, int x, int y, u16 color, int alpha = 32);
    /// @brief Big clock digits ("0123456789:/"), mid: 21 px instead of 35.
    int Digits(UiCanvas& c, const char* text, int x, int y, u16 color, bool mid, Align align = Align::Left);
    int DigitsWidth(const char* text, bool mid);

    // ---- page parts
    /// @brief The page background (cached gradient).
    void Background(UiCanvas& c, int y = 0, int h = 192);
    /// @brief The status bar: page title and icon left; the clock and the
    ///        battery right.
    void StatusBar(UiCanvas& c, UiIcon icon, const char* title, const char* right = nullptr);

    struct Hint
    {
        const char* key;   // "A", "B", "X", "Y", "L", "R", "START", "SELECT", or null
        const char* label;
        int id;            // what a touch returns
        bool primary;      // an accent pill
        bool right;        // in the right group
    };
    /// @brief The hint bar; every hint is also a touch button.
    void HintBar(UiCanvas& c, const Hint* hints, int count);
    /// @brief The id of the hint the pen just went down on, or -1.
    int HintTapped(const Hint* hints, int count);

    /// @brief The round button glyph of a key ("A") or a pill ("START").
    int KeyGlyph(UiCanvas& c, const char* key, int x, int y, u16 back, u16 fore);
    int KeyGlyphWidth(const char* key);

    void Card(UiCanvas& c, int x, int y, int w, int h, int r = 6, u16 color = 0, bool shadow = false);
    /// @brief The cursor highlight drawn into a picture (dialogs); pages use
    ///        the hardware cursor below.
    void Highlight(UiCanvas& c, int x, int y, int w, int h, int r = 6, int strength = 32);
    /// @brief A switch, t 0 (off) .. 16 (on).
    void Toggle(UiCanvas& c, int x, int y, int t, bool enabled = true);
    constexpr int TOGGLE_W = 28;
    constexpr int TOGGLE_H = 16;
    /// @brief Tabs in a pill; pos16: the selection's left edge in 1/16 px
    ///        (animated), or -1 for the selected one.
    void Segmented(UiCanvas& c, int x, int y, int w, int h, const char* const* labels, int count,
        int selected, int pos16 = -1, const bool* disabled = nullptr);
    /// @brief The tab the pen just went down on, or -1.
    int SegmentedTapped(int x, int y, int w, int h, int count);
    void ScrollBar(UiCanvas& c, int x, int y, int h, int total, int visible, int offset);
    void ProgressBar(UiCanvas& c, int x, int y, int w, int h, u32 done, u32 total, u16 color = 0);
    /// @brief A turning ring of dots.
    void Spinner(UiCanvas& c, int cx, int cy, u16 color);
    /// @brief A small rounded label ("GBA", "已选 3").
    int Badge(UiCanvas& c, int x, int y, const char* text, u16 back, u16 fore, Align align = Align::Left);

    // ---- the cursor: the highlight of the bottom page, drawn by the 2D
    //      hardware over the picture (sprites), so moving it redraws nothing
    /// @brief Puts the cursor there from the next frame on; only the rows
    ///        clipY .. clipY + clipH show it (a list's view). Cheap: call it
    ///        every frame with where the cursor is now.
    void SetCursor(int x, int y, int w, int h, int r, int clipY = 0, int clipH = 192);
    /// @brief Takes the cursor away at once (an empty list).
    void HideCursor();
    /// @brief A dialog covers the page: no cursor, and the status bar's
    ///        clock isn't kept up to date until the page draws one again.
    void CoverPage();

    /// @brief Whether the toast moved or went away since it was last drawn
    ///        (it slides only at the start and at the end).
    bool ToastDirty();

    /// @brief A short message on the bottom screen for a few seconds.
    void Toast(const char* text, bool warning = false);
    /// @brief Draws the toast over the bottom picture if one is showing;
    ///        returns whether it did (the page redraws while it shows).
    bool DrawToast(UiCanvas& c);
    bool ToastShowing();

    /// @brief "12:34" and whether the battery is low (-1 unknown).
    void ClockText(char* dst, int size);
    int BatteryLow();
    void SetBatterySource(int (*source)());
}
