#include "OfflineAnalysis.h"
#include <JuceHeader.h>
#include "mx_tune.h"
#include <algorithm>
#include <cmath>

bool slice_clip_analysis(const clip_analysis& source, double begin, double end, clip_analysis& result)
{
    if (&source == &result || source.contour.empty() || !std::isfinite(source.duration)
        || !std::isfinite(begin) || !std::isfinite(end) || begin < 0.0
        || end <= begin || end > static_cast<double>(source.duration) + 0.001)
        return false;
    end = std::min(end, static_cast<double>(source.duration));
    if (end <= begin) return false;
    clip_analysis sliced;
    sliced.duration = static_cast<float>(end - begin);
    clip_analysis::frame initial {};
    for (const auto& frame : source.contour)
    {
        if (frame.time <= begin) initial = frame;
        else if (frame.time < end)
            sliced.contour.push_back({static_cast<float>(frame.time - begin), frame.pitch, frame.confidence});
    }
    sliced.contour.insert(sliced.contour.begin(), {0.0f, initial.pitch, initial.confidence});
    for (double time : source.transients)
        if (time >= begin && time < end) sliced.transients.push_back(time - begin);
    result = std::move(sliced);
    return true;
}

clip_analysis analyze_audio_file(const juce::File& file, const std::atomic<bool>& cancelled,
                                 std::string& error)
{
    clip_analysis result;
    error.clear();
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (!reader) { error = "The audio file could not be opened."; return {}; }
    if (!std::isfinite(reader->sampleRate) || reader->sampleRate < 8000 || reader->sampleRate > 192000
        || reader->numChannels < 1 || reader->numChannels > 2 || reader->lengthInSamples <= 0
        || reader->lengthInSamples / reader->sampleRate > 600.0)
    {
        error = "Use mono or stereo audio at 8–192 kHz, up to 10 minutes long.";
        return {};
    }
    const int rate = juce::roundToInt(reader->sampleRate);
    constexpr int block = 4096;
    juce::AudioBuffer<float> buffer(static_cast<int>(reader->numChannels), block);
    int channel = 0;
    if (reader->numChannels == 2)
    {
        double energy[2] = {};
        const auto limit = std::min<juce::int64>(reader->lengthInSamples, 3LL * rate);
        for (juce::int64 pos = 0; pos < limit; pos += block)
        {
            if (cancelled.load()) return {};
            const int count = static_cast<int>(std::min<juce::int64>(block, limit - pos));
            if (!reader->read(&buffer, 0, count, pos, true, true))
            { error = "The audio file could not be read."; return {}; }
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < count; ++i)
                    energy[c] += static_cast<double>(buffer.getSample(c, i)) * buffer.getSample(c, i);
        }
        channel = energy[1] > energy[0] ? 1 : 0;
    }
    mx_tune engine(rate);
    engine.enable_track(true);
    for (juce::int64 pos = 0; pos < reader->lengthInSamples; pos += block)
    {
        if (cancelled.load()) return {};
        const int count = static_cast<int>(std::min<juce::int64>(block, reader->lengthInSamples - pos));
        if (!reader->read(&buffer, 0, count, pos, true, true))
        { error = "The audio file could not be read."; return {}; }
        engine.scan(buffer.getReadPointer(channel), count, static_cast<float>(pos / reader->sampleRate));
    }
    result.duration = static_cast<float>(reader->lengthInSamples / reader->sampleRate);
    for (const auto& entry : engine.get_manual_tune().get_inpitch(0.0f, result.duration))
        result.contour.push_back({entry.second, entry.first.pitch, entry.first.conf});
    result.transients = engine.get_scan_transients();
    if (result.contour.empty()) error = "No pitch contour was detected in this file.";
    return result;
}
