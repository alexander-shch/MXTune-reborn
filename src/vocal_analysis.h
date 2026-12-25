#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace vocal_analysis
{
struct pitch_frame
{
    double time;
    float pitch;       // Semitones relative to A4
    float confidence;
};

struct vibrato
{
    float rate_hz = 0.0f;
    float depth_semitones = 0.0f; // Peak deviation
    float confidence = 0.0f;    // Fraction of detrended energy explained
};

// Fit a sinusoid to the voiced contour after removing a linear pitch trend.
// Short, unvoiced, or essentially flat contours produce no estimate.
inline vibrato estimate_vibrato(const std::vector<pitch_frame>& frames)
{
    struct point { double t, y; };
    std::vector<point> points;
    for (const auto& f : frames)
        if (std::isfinite(f.time) && std::isfinite(f.pitch) && std::isfinite(f.confidence)
            && f.confidence >= 0.7f && (points.empty() || f.time > points.back().t))
            points.push_back({f.time, f.pitch});
    if (points.size() < 20 || points.back().t - points.front().t < 0.35)
        return {};

    const double origin = points.front().t;
    double sx = 0, sy = 0, sxx = 0, sxy = 0;
    for (auto& p : points)
    {
        p.t -= origin;
        sx += p.t; sy += p.y; sxx += p.t * p.t; sxy += p.t * p.y;
    }
    const double n = static_cast<double>(points.size());
    const double denominator = n * sxx - sx * sx;
    if (denominator < 1e-12) return {};
    const double slope = (n * sxy - sx * sy) / denominator;
    const double intercept = (sy - slope * sx) / n;
    double energy = 0;
    for (auto& p : points)
    {
        p.y -= intercept + slope * p.t;
        energy += p.y * p.y;
    }
    if (energy / n < 0.0008) return {};

    vibrato best;
    for (int step = 0; step <= 100; ++step)
    {
        const double frequency = 4.0 + step * 0.05;
        double ss = 0, cc = 0, sc = 0, ys = 0, yc = 0;
        for (const auto& p : points)
        {
            const double phase = 6.283185307179586 * frequency * p.t;
            const double s = std::sin(phase), c = std::cos(phase);
            ss += s * s; cc += c * c; sc += s * c;
            ys += p.y * s; yc += p.y * c;
        }
        const double det = ss * cc - sc * sc;
        if (det < 1e-9) continue;
        const double a = (ys * cc - yc * sc) / det;
        const double b = (yc * ss - ys * sc) / det;
        const float confidence = static_cast<float>(std::clamp((a * ys + b * yc) / energy, 0.0, 1.0));
        if (confidence > best.confidence)
            best = {static_cast<float>(frequency), static_cast<float>(std::hypot(a, b)), confidence};
    }
    return best.confidence >= 0.5f && best.depth_semitones >= 0.04f ? best : vibrato{};
}

// Streaming short-window energy detector. Supply contiguous samples at one rate.
class transient_detector
{
public:
    void reset(double rate, double time)
    {
        _rate = rate;
        _time = time;
        _hop = rate >= 1000.0 && rate <= 384000.0 ? std::max<std::size_t>(1, static_cast<std::size_t>(rate * 0.005)) : 0;
        _count = 0;
        _energy = _previous = 0.0;
        _last = 0.0f;
        _lastOnset = time - 1.0;
    }

    bool push(float input, double& onset)
    {
        if (!_hop) return false;
        const float sample = std::isfinite(input) ? input : 0.0f;
        const double high = static_cast<double>(sample) - _last;
        _energy += static_cast<double>(sample) * sample + 0.5 * high * high;
        _last = sample;
        if (++_count < _hop) return false;
        const double energy = _energy / static_cast<double>(_count);
        const double time = _time;
        const bool found = energy > 1e-5 && energy > 4.0 * std::max(_previous, 1e-8)
            && time - _lastOnset >= 0.05;
        if (found) { onset = time; _lastOnset = time; }
        _previous = energy > _previous ? 0.5 * _previous + 0.5 * energy
                                       : 0.85 * _previous + 0.15 * energy;
        _time += static_cast<double>(_count) / _rate;
        _count = 0;
        _energy = 0.0;
        return found;
    }

private:
    double _rate = 0.0, _time = 0.0, _energy = 0.0, _previous = 0.0, _lastOnset = -1.0;
    std::size_t _hop = 0, _count = 0;
    float _last = 0.0f;
};

inline std::vector<double> detect_transients(const float* samples, std::size_t count, double rate)
{
    std::vector<double> result;
    if (!samples || !std::isfinite(rate) || rate < 1000.0 || rate > 384000.0) return result;
    transient_detector detector;
    detector.reset(rate, 0.0);
    for (std::size_t i = 0; i < count; ++i)
    {
        double onset;
        if (detector.push(samples[i], onset)) result.push_back(onset);
    }
    return result;
}
}
