#pragma once
#include "common.h"
#include "ViewerGfx.h"
#include "core/math/Point.h"

/// One DS screen as the viewer uses it: two 8 bit bitmap layers that pages slide between
/// (BG3 shows the page, BG2 the page coming in or a menu), turned by the affine
/// registers when the console is held like a book.
///
/// The bottom screen is the main engine, with its layers in VRAM A and a menu layer in
/// VRAM B; the top screen is the sub engine, with both layers in VRAM C.
class ViewerScreen
{
public:
    enum class Rotation : u8
    {
        None,   // console held normally
        Left,   // turned a quarter to the left: top screen on the left, touch screen on the right
        Right,  // turned a quarter to the right: touch screen on the left
        UpsideDown // turned half round: the touch screen on top
    };

    void Init(bool mainEngine);
    void SetRotation(Rotation rotation);
    Rotation GetRotation() const { return _rotation; }

    bool IsUpright() const { return _rotation == Rotation::None || _rotation == Rotation::UpsideDown; }
    int Width() const { return IsUpright() ? 256 : 192; }
    int Height() const { return IsUpright() ? 192 : 256; }

    /// The page shown now.
    vgfx::Canvas8 Front() const { return Canvas(_buffers[_front]); }
    /// The other layer, where the next page is drawn before it slides in.
    vgfx::Canvas8 Back() const { return Canvas(_buffers[_front ^ 1]); }
    /// The menu layer (bottom screen only), the one to draw on: it is not the one on show. Two
    /// are kept and swapped after a draw, so a menu drawn again never shows half done.
    vgfx::Canvas8 Menu() const { return Canvas(_menuBuffers[_menuFront ^ 1]); }
    void SwapMenu() { _menuFront ^= 1; }
    /// Both menu layers transparent.
    void ClearMenu();
    void SwapLayers() { _front ^= 1; }

    /// Smooth scrolling: the page layer is a 256 row ring that wraps, shown from row \p y.
    /// Off (the default) it is a plain page.
    void SetScroll(int y, bool ring) { _scrollY = y; _ring = ring; }

    /// Writes the registers for a frame. frontShift and backShift move the two page
    /// layers along the page's own x axis; backVisible shows the back layer.
    /// menuShift moves the menu layer along the page's y axis, menuVisible shows it and
    /// darkens the page under it.
    void Apply(int frontShift, int backShift, bool backVisible, int menuShift, bool menuVisible, int darken);

    /// Turns a touch on this screen into page coordinates.
    Point ToPage(Point screen) const;

    vu16* Palette() const { return _main ? (vu16*)0x05000000 : (vu16*)0x05000400; }

private:
    vgfx::Canvas8 Canvas(u8* pixels) const { return { pixels, Width(), Height() }; }
    void SetLayer(int bg, u8* buffer, int shiftX, int shiftY, bool visible, int priority);

    bool _main = true;
    Rotation _rotation = Rotation::None;
    u8* _buffers[2] = { nullptr, nullptr };
    u8* _menuBuffers[2] = { nullptr, nullptr };
    int _menuFront = 0;
    int _front = 0;
    int _scrollY = 0;
    bool _ring = false;
};
