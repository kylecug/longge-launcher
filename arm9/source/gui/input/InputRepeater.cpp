#include "common.h"
#include "gui/FrameRate.h"
#include "InputRepeater.h"

void InputRepeater::Update()
{
    _inputProvider->Update();
    InputKey curKeys = _inputProvider->GetCurrentKeys();
    InputKey repKeys = InputKey::None;
    // a frame is shorter at a faster refresh rate: the time it adds is 263 lines' worth at 60 Hz, so a held key
    // repeats at the same speed in real time
    const u32 elapsed = KeyRepeat::kFrame60 * 263 / FrameRate::Lines();
    if (_state == State::Idle)
    {
        if (static_cast<bool>(curKeys & _repeatMask))
        {
            _state = State::Repeating;
            _timer.Press();
            repKeys = curKeys & _repeatMask;
        }
    }
    else
    {
        if (static_cast<bool>(curKeys & _repeatMask))
        {
            if (_timer.Tick(elapsed))
                repKeys = curKeys & _repeatMask;
        }
        else
        {
            _state = State::Idle;
        }
    }

    InputKey lastRepKeys = _currentKeys & _repeatMask;
    _currentKeys = curKeys | repKeys;
    _triggeredKeys = _inputProvider->GetTriggeredKeys() | repKeys;
    _releasedKeys = _inputProvider->GetReleasedKeys() | (lastRepKeys & (lastRepKeys ^ repKeys));
    Point touchPoint;
    if (_inputProvider->GetCurrentTouchPoint(touchPoint))
    {
        _currentTouchPoint = touchPoint;
    }
    else
    {
        _currentTouchPoint = Point(0, 0);
    }
}

void InputRepeater::Reset()
{
    InputProvider::Reset();
    _inputProvider->Reset();
    _state = State::Idle;
    _frameCounter = 0;
}
