#pragma once
#include "InputProvider.h"
#include "KeyRepeat.h"

/// @brief Input provider that wraps another input provider and adds key repetition on top of it, at SuperFW's speed
///        (KeyRepeat.h). The two delays the constructor takes are no longer used: one pattern for all screens.
class InputRepeater : public InputProvider
{
public:
    InputRepeater(InputProvider* inputProvider, InputKey repeatMask, u16 firstRepeatDelay, u16 nextRepeatDelay)
        : _inputProvider(inputProvider), _state(State::Idle)
        , _frameCounter(0), _repeatMask(repeatMask & ~InputKey::Touch)
        , _firstRepeatDelayFrames(firstRepeatDelay)
        , _nextRepeatDelayFrames(nextRepeatDelay) { }

    void Update() override;
    void Reset() override;

private:
    enum class State
    {
        Idle,
        Repeating
    };

    InputProvider* _inputProvider;
    State _state;
    KeyRepeat::Timer _timer;
    u16 _frameCounter;
    InputKey _repeatMask;
    u16 _firstRepeatDelayFrames;
    u16 _nextRepeatDelayFrames;
};
