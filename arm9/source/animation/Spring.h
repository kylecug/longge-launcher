#pragma once
#include "common.h"
#include <cstdlib>
#include "gui/FrameRate.h"

/// @brief A critically damped spring that follows a target, in whole pixels with
///        8 fraction bits inside. Unlike a timed animation it keeps its speed when the
///        target moves again before it arrived, so a held d-pad glides instead of
///        restarting (and lagging further behind) on every key repeat.
class Spring
{
public:
    /// @brief Stiffness presets: how fast it settles (about 4 / omega frames at 60 Hz).
    enum class Speed
    {
        /// About 150 ms: scrolling.
        Fast,
        /// About 180 ms: the selection glides a little behind the cursor.
        Glide
    };

    constexpr Spring() { }

    explicit constexpr Spring(int value)
        : _value(value << 8), _target(value << 8), _velocity(0) { }

    /// @brief Jumps straight to the value and stops.
    void Set(int value)
    {
        _value = _target = value << 8;
        _velocity = 0;
    }

    void SetTarget(int target) { _target = target << 8; }

    /// @brief Moves the value and the target by the same amount, as when what the value is
    ///        measured from moved.
    void Shift(int delta)
    {
        _value += delta << 8;
        _target += delta << 8;
    }

    /// @brief Keeps the value inside [min, max]; touching a bound stops the motion into it.
    void Clamp(int min, int max)
    {
        if (_value < (min << 8))
        {
            _value = min << 8;
            if (_velocity < 0)
                _velocity = 0;
        }
        else if (_value > (max << 8))
        {
            _value = max << 8;
            if (_velocity > 0)
                _velocity = 0;
        }
    }

    void Update(Speed speed = Speed::Fast)
    {
        if (IsSettled())
            return;
        // omega^2 and 2 * omega in 1/256 units, per frame; 75 Hz frames are shorter
        // at 60 Hz: omega 0.45 (fast) or 0.40 (glide); shorter frames scale omega down
        int lines = FrameRate::Lines();
        int k, d;
        if (speed == Speed::Fast)
        {
            k = 52;
            d = 230;
        }
        else
        {
            k = 41;
            d = 205;
        }
        if (lines != 263)
        {
            k = (k * lines * lines + 263 * 263 / 2) / (263 * 263);
            d = (d * lines + 131) / 263;
        }
        int diff = _target - _value;
        _velocity += (diff * k - _velocity * d) >> 8;
        _value += _velocity;
        if (std::abs(_target - _value) < 96 && std::abs(_velocity) < 96)
        {
            _value = _target;
            _velocity = 0;
        }
    }

    bool IsSettled() const { return _value == _target && _velocity == 0; }

    int GetValue() const { return (_value + 128) >> 8; }
    int GetTargetValue() const { return (_target + 128) >> 8; }

private:
    int _value = 0;
    int _target = 0;
    int _velocity = 0;
};
