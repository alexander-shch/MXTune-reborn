#pragma once

#include <algorithm>
#include <cmath>

// Separates slow pitch movement from faster modulation at detector frame rate.
// Both controls at zero preserve the original instantaneous correction.
class pitch_motion
{
public:
    void reset() { _ready = false; _unvoiced = 0.0f; }

    void unvoiced(float elapsed)
    {
        if (std::isfinite(elapsed) && elapsed > 0.0f)
        {
            _unvoiced += elapsed;
            if (_unvoiced >= 0.1f) reset();
        }
    }

    template <typename Tuner>
    float correction(float pitch, float elapsed, Tuner& tuner, float drift, float vibrato)
    {
        if (!std::isfinite(pitch)) return 0.0f;
        drift = std::isfinite(drift) ? std::clamp(drift, 0.0f, 1.0f) : 0.0f;
        vibrato = std::isfinite(vibrato) ? std::clamp(vibrato, 0.0f, 1.0f) : 0.0f;
        if (!_ready)
        {
            _slow = _center = pitch;
            _ready = true;
        }
        else if (std::isfinite(elapsed) && elapsed > 0.0f)
        {
            const float dt = std::min(elapsed, 0.1f);
            _slow += -std::expm1(-18.849556f * dt) * (pitch - _slow);
            _center += -std::expm1(-3.769911f * dt) * (_slow - _center);
        }
        _unvoiced = 0.0f;
        const float instant = tuner.tune(pitch) - pitch;
        if (drift == 0.0f && vibrato == 0.0f) return instant;
        const float slowCorrection = tuner.tune(_slow) - _slow;
        const float preserved = instant + vibrato * (slowCorrection - instant);
        if (drift == 0.0f) return preserved;
        const float centered = tuner.tune(_center) - _center
            - (_slow - _center) - (1.0f - vibrato) * (pitch - _slow);
        return preserved + drift * (centered - preserved);
    }

private:
    bool _ready = false;
    float _slow = 0.0f, _center = 0.0f, _unvoiced = 0.0f;
};
