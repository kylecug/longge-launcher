#pragma once
#include "common.h"
#include "gui/font/nitroFont2.h"

/// @brief Drawing for the text reader and the picture viewer, which draw with the CPU
///        into bitmap backgrounds instead of the browser's OBJ and 3D views.
///
/// An 8 bit canvas draws in palette "ramps": 16 entries that run from one colour to
/// another. A glyph pixel of coverage v (0 to 15) on ramp R is entry R + v, so text is
/// antialiased against whatever plain colour the ramp starts from. Entry 0 is the
/// transparent one of a bitmap background and is only used where a layer must let the
/// one below show through.
namespace vgfx
{
    /// Palette layout shared by every 8 bit screen of the viewer.
    enum Ramp : u8
    {
        kClear = 0,          // transparent
        kRampText = 16,      // background -> text
        kRampDim = 32,       // background -> secondary text
        kRampAccent = 48,    // background -> accent
        kRampPanel = 64,     // background -> panel (rounded panel edges)
        kRampPanelText = 80, // panel -> text
        kRampPanelDim = 96,  // panel -> secondary text
        kRampPanelAccent = 112, // panel -> accent (highlight edges)
        kRampOnAccent = 128, // accent -> text on the accent
        kRampTrack = 144,    // panel -> track (sliders, dividers)
        kCubeBase = 160,     // 4x4x6 colour cube for small pictures (96 entries)
    };

    inline u8 Bg() { return kRampText; }            // ramp start = plain background
    inline u8 Panel() { return kRampPanelText; }
    inline u8 Accent() { return kRampAccent + 15; }

    struct Colors
    {
        u16 background;
        u16 text;
        u16 dim;
        u16 accent;
        u16 panel;
        u16 onAccent;
        u16 track;
    };

    /// Fills the 8 bit palette of one screen with the ramps for the given colours.
    void BuildPalette(vu16* palette, const Colors& colors);

    /// Mixes two RGB555 colours, t from 0 (a) to 16 (b).
    u16 Mix(u16 a, u16 b, int t);

    struct Canvas8
    {
        u8* pixels;    // row stride is always 256
        int width;     // logical size of the page
        int height;

        void Fill(u8 index) const;
        void FillRect(int x, int y, int w, int h, u8 index) const;
        /// Rounded rectangle, edges antialiased on the given ramp (ramp start = the colour
        /// under it, ramp end = the fill).
        void RoundRect(int x, int y, int w, int h, int radius, u8 ramp) const;
        /// A filled pill or rounded box with hard edges, for layers drawn over others.
        void Pill(int x, int y, int w, int h, u8 index, int radius = -1) const;
        void HLine(int x, int y, int w, u8 index) const { FillRect(x, y, w, 1, index); }
    };

    struct Canvas16
    {
        u16* pixels;   // row stride is always 256
        int width;
        int height;
    };

    /// Text with the built-in Latin font and the CJK font from the SD card.
    class TextFont
    {
    public:
        /// body: Latin glyphs from Regular 10, the rest from the fallback font.
        static void Init();
        static int Ascent() { return 12; }
        static int LineHeight() { return 15; }
        /// Horizontal advance of a character in pixels.
        static int Advance(u16 c);
        /// Draws one character with its baseline at y + Ascent(). Returns the advance.
        static int DrawChar(const Canvas8& canvas, int x, int y, u16 c, u8 ramp);
        /// Draws a UTF-16 string, cut with "…" when wider than maxWidth (0: no limit).
        static int DrawString(const Canvas8& canvas, int x, int y, const char16_t* text, u8 ramp, int maxWidth = 0);
        static int Measure(const char16_t* text);
        /// Same for UTF-8 strings.
        static int DrawUtf8(const Canvas8& canvas, int x, int y, const char* text, u8 ramp, int maxWidth = 0);
        static int MeasureUtf8(const char* text);
        /// Small font (Medium 7.5) for footers, Latin only.
        static int DrawSmall(const Canvas8& canvas, int x, int y, const char* text, u8 ramp);
        static int MeasureSmall(const char* text);
        static bool HasCjk() { return sCjk != nullptr; }

    private:
        static const nft2_header_t* sLatin;
        static const nft2_header_t* sSmall;
        static const nft2_header_t* sCjk;
    };

    /// Decodes one UTF-8 character; advances p.
    u32 NextUtf8(const char*& p);
}
