#pragma once
#include "common.h"
#include "gui/input/PadInputSource.h"
#include "gui/input/KeyRepeat.h"
#include "gui/FrameRate.h"
#include "gui/input/TouchInputSource.h"

/// Buttons and touch for the viewer screens, sampled once a frame, with key repeat.
class ViewerInput
{
public:
    enum : u32
    {
        A = 1 << 0, B = 1 << 1, Select = 1 << 2, Start = 1 << 3,
        Right = 1 << 4, Left = 1 << 5, Up = 1 << 6, Down = 1 << 7,
        R = 1 << 8, L = 1 << 9, X = 1 << 10, Y = 1 << 11,
        Repeatable = Right | Left | Up | Down | R | L
    };

    /// Which way the page is turned (ViewerScreen::Rotation as a number: 0 none, 1 left,
    /// 2 right): the directions then mean what they do on the page, not on the console.
    void SetRotation(int rotation) { _rotation = rotation; }

    void Sample()
    {
        u32 now = Remap((u32)_pad.Sample() & 0xFFF);
        _down = now & ~_held;
        _held = now;
        _repeat = _down;
        if (now & Repeatable)
        {
            // SuperFW's pattern, as everywhere in the launcher (gui/input/KeyRepeat.h)
            if (_down & Repeatable)
                _timer.Press();
            else if (_timer.Tick(KeyRepeat::kFrame60 * 263 / FrameRate::Lines()))
                _repeat |= now & Repeatable;
        }
        Point p(0, 0);
        bool touching = _touch.Sample(p);
        _touchDown = touching && !_touching;
        _touchUp = !touching && _touching;
        if (touching)
        {
            if (_touchDown)
                _touchStart = p;
            _touchPrev = _touching ? _touchPos : p;
            _touchPos = p;
        }
        _touching = touching;
    }

    u32 Pressed() const { return _down; }
    u32 Held() const { return _held; }
    /// Down, plus repeats while a direction or shoulder button is held.
    u32 Repeat() const { return _repeat; }
    bool Touching() const { return _touching; }
    bool TouchDown() const { return _touchDown; }
    bool TouchUp() const { return _touchUp; }
    Point TouchPos() const { return _touchPos; }
    Point TouchPrev() const { return _touchPrev; }
    Point TouchStart() const { return _touchStart; }

    /// Ignores buttons held when the screen opened until they are let go.
    void SwallowHeld() { _held = 0xFFF; }

private:
    /// A console turned a quarter to the left has its Up toward the page's left, its Right
    /// toward the page's top; turned to the right, its Up is toward the page's right and its
    /// Right toward the page's bottom.
    u32 Remap(u32 keys) const
    {
        if (_rotation == 0)
            return keys;
        constexpr u32 kDirections = Right | Left | Up | Down;
        u32 mapped = keys & ~kDirections;
        auto has = [keys] (u32 key) { return (keys & key) != 0; };
        if (_rotation == 1)
        {
            if (has(Down)) mapped |= Right;
            if (has(Up)) mapped |= Left;
            if (has(Right)) mapped |= Up;
            if (has(Left)) mapped |= Down;
        }
        else if (_rotation == 3)
        {
            // upside down: every direction the other way
            if (has(Up)) mapped |= Down;
            if (has(Down)) mapped |= Up;
            if (has(Left)) mapped |= Right;
            if (has(Right)) mapped |= Left;
        }
        else
        {
            if (has(Up)) mapped |= Right;
            if (has(Down)) mapped |= Left;
            if (has(Right)) mapped |= Down;
            if (has(Left)) mapped |= Up;
        }
        return mapped;
    }

    int _rotation = 0;
    PadInputSource _pad;
    TouchInputSource _touch;
    u32 _held = 0xFFF;
    u32 _down = 0;
    u32 _repeat = 0;
    KeyRepeat::Timer _timer;
    bool _touching = false;
    bool _touchDown = false;
    bool _touchUp = false;
    Point _touchPos = Point(0, 0);
    Point _touchPrev = Point(0, 0);
    Point _touchStart = Point(0, 0);
};
