#pragma once

#include <algorithm>
#include <cmath>

// Smooth the correction amount between detector frames. Unvoiced frames use
// the last valid correction while it fades to zero.
class voiced_correction
{
public:
    void reset()
    {
        _gain = 0.0f;
        _last_correction = 0.0f;
    }

    float update(float correction, bool voiced, float elapsed_seconds)
    {
        if (!std::isfinite(elapsed_seconds) || elapsed_seconds <= 0.0f)
            return _gain * _last_correction;

        voiced = voiced && std::isfinite(correction);
        if (voiced)
        {
            _last_correction = correction;
            _gain = std::min(1.0f, _gain + elapsed_seconds / 0.005f);
        }
        else
        {
            _gain = std::max(0.0f, _gain - elapsed_seconds / 0.020f);
            if (_gain == 0.0f)
                _last_correction = 0.0f;
        }
        return _gain * _last_correction;
    }

private:
    float _gain = 0.0f;
    float _last_correction = 0.0f;
};
