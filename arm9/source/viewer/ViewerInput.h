#pragma once
#include "common.h"
#include "gui/input/PadInputSource.h"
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

    void Sample()
    {
        u32 now = (u32)_pad.Sample() & 0xFFF;
        _down = now & ~_held;
        _held = now;
        _repeat = _down;
        if (now & Repeatable)
        {
            if (_down & Repeatable)
                _repeatTimer = 22;
            else if (--_repeatTimer == 0)
            {
                _repeat |= now & Repeatable;
                _repeatTimer = 5;
            }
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
    PadInputSource _pad;
    TouchInputSource _touch;
    u32 _held = 0xFFF;
    u32 _down = 0;
    u32 _repeat = 0;
    int _repeatTimer = 0;
    bool _touching = false;
    bool _touchDown = false;
    bool _touchUp = false;
    Point _touchPos = Point(0, 0);
    Point _touchPrev = Point(0, 0);
    Point _touchStart = Point(0, 0);
};
