#include "common.h"
#include <libtwl/gfx/gfx.h>
#include <libtwl/gfx/gfxBackground.h>
#include "ViewerScreen.h"

#define REG_DISPCNT_SUB_32  (*(vu32*)0x04001000)

void ViewerScreen::Init(bool mainEngine)
{
    _main = mainEngine;
    if (_main)
    {
        _buffers[0] = (u8*)0x06000000;
        _buffers[1] = (u8*)0x06010000;
        _menuBuffers[0] = (u8*)0x06020000;
        _menuBuffers[1] = (u8*)0x06030000; // VRAM B is 128 KB: two layers
    }
    else
    {
        _buffers[0] = (u8*)0x06200000;
        _buffers[1] = (u8*)0x06210000;
        _menuBuffers[0] = _menuBuffers[1] = nullptr;
    }
    _front = 0;
    _menuFront = 0;
}

void ViewerScreen::ClearMenu()
{
    for (int i = 0; i < 2; i++)
        if (_menuBuffers[i])
            Canvas(_menuBuffers[i]).Fill(vgfx::kClear);
}

void ViewerScreen::SetRotation(Rotation rotation)
{
    _rotation = rotation;
}

static inline vu16* bgReg(bool main, int offset)
{
    return (vu16*)((main ? 0x04000000 : 0x04001000) + offset);
}

void ViewerScreen::SetLayer(int bg, u8* buffer, int shiftX, int shiftY, bool visible, int priority)
{
    (void)visible;
    u32 base = ((u32)buffer & 0x7FFFF) >> 14; // in 16 KB steps from the engine's BG start
    // 256 colour bitmap, 256x256, no wraparound
    *bgReg(_main, 0x08 + bg * 2) = priority | (bg == 3 && _ring ? (1 << 13) : 0) | (1 << 7) | (base << 8) | (1 << 14);
    int pa, pb, pc, pd, x, y;
    switch (_rotation)
    {
        case Rotation::Left:
            pa = 0; pb = 256; pc = -256; pd = 0; x = 0; y = 255 << 8;
            break;
        case Rotation::Right:
            pa = 0; pb = -256; pc = 256; pd = 0; x = 191 << 8; y = 0;
            break;
        case Rotation::UpsideDown:
            pa = -256; pb = 0; pc = 0; pd = -256; x = 255 << 8; y = 191 << 8;
            break;
        default:
            pa = 256; pb = 0; pc = 0; pd = 256; x = 0; y = 0;
            break;
    }
    x += shiftX << 8;
    y += shiftY << 8;
    int regBase = bg == 2 ? 0x20 : 0x30;
    *(vs16*)bgReg(_main, regBase + 0) = pa;
    *(vs16*)bgReg(_main, regBase + 2) = pb;
    *(vs16*)bgReg(_main, regBase + 4) = pc;
    *(vs16*)bgReg(_main, regBase + 6) = pd;
    *(vs32*)bgReg(_main, regBase + 8) = x;
    *(vs32*)bgReg(_main, regBase + 12) = y;
}

void ViewerScreen::Apply(int frontShift, int backShift, bool backVisible, int menuShift, bool menuVisible, int darken)
{
    SetLayer(3, _buffers[_front], frontShift, _ring ? _scrollY : 0, true, 1);
    bool bg2 = false;
    if (menuVisible && _menuBuffers[0])
    {
        SetLayer(2, _menuBuffers[_menuFront], 0, menuShift, true, 0);
        bg2 = true;
    }
    else if (backVisible)
    {
        SetLayer(2, _buffers[_front ^ 1], backShift, 0, true, 0);
        bg2 = true;
    }
    u32 dispcnt = 0x10000 | 5 | (1 << 11) | (bg2 ? (1 << 10) : 0);
    if (_main)
    {
        REG_DISPCNT = dispcnt;
        REG_BLDCNT = darken > 0 ? ((1 << 3) | (3 << 6)) : 0;
        REG_BLDY = darken;
    }
    else
    {
        REG_DISPCNT_SUB_32 = dispcnt;
        REG_BLDCNT_SUB = darken > 0 ? ((1 << 3) | (3 << 6)) : 0;
        REG_BLDY_SUB = darken;
    }
}

Point ViewerScreen::ToPage(Point p) const
{
    switch (_rotation)
    {
        case Rotation::Left:
            return Point(p.y, 255 - p.x);
        case Rotation::Right:
            return Point(191 - p.y, p.x);
        case Rotation::UpsideDown:
            return Point(255 - p.x, 191 - p.y);
        default:
            return p;
    }
}
