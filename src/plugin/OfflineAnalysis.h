#pragma once

#include <atomic>
#include <vector>
#include <string>

namespace vocal_analysis
{
struct pitch_frame;
struct scan_result;
}

namespace juce { class File; }

struct clip_analysis
{
    float duration = 0.0f;
    // Each frame begins a constant-pitch interval. The last interval ends at duration.
    struct frame { float time, pitch, confidence; };
    std::vector<frame> contour;
    std::vector<double> transients;
};

// Runs off the audio thread. An empty error indicates success.
clip_analysis analyze_audio_file(const juce::File& file, const std::atomic<bool>& cancelled,
                                 std::string& error);

// Extract an un-stretched region in source time, with timestamps relative to its start.
bool slice_clip_analysis(const clip_analysis& source, double begin, double end, clip_analysis& result);
