#include "ARAIntegration.h"

#if JucePlugin_Enable_ARA

#include "mx_tune.h"
#include <algorithm>
#include <cmath>
#include <map>

namespace
{
class Modification final : public juce::ARAAudioModification
{
public:
    using ARAAudioModification::ARAAudioModification;
    clip_analysis analysis;
};

class EditorView final : public juce::ARAEditorView, private juce::ARAPlaybackRegion::Listener
{
public:
    using ARAEditorView::ARAEditorView;
    ~EditorView() override { select(nullptr); }

    void doNotifySelection(const ARA::PlugIn::ViewSelection* selection) noexcept override
    {
        ARAEditorView::doNotifySelection(selection);
        auto regions = selection != nullptr ? selection->getEffectivePlaybackRegions<juce::ARAPlaybackRegion>()
                                             : std::vector<juce::ARAPlaybackRegion*>{};
        select(regions.empty() ? nullptr : regions.front());
    }

    juce::ARAPlaybackRegion* region() const { return selected; }

private:
    void select(juce::ARAPlaybackRegion* region)
    {
        if (selected == region) return;
        if (selected) selected->removeListener(this);
        selected = region;
        if (selected) selected->addListener(this);
    }

    void willDestroyPlaybackRegion(juce::ARAPlaybackRegion* region) override
    {
        if (selected == region) selected = nullptr;
    }

    juce::ARAPlaybackRegion* selected = nullptr;
};

clip_analysis scan_source(juce::ARAAudioSource* source)
{
    clip_analysis result;
    if (!source || !source->isSampleAccessEnabled()) return result;
    const double sampleRate = source->getSampleRate();
    const auto length = source->getSampleCount();
    const auto channels = source->getChannelCount();
    if (!std::isfinite(sampleRate) || sampleRate < 8000 || sampleRate > 192000
        || length <= 0 || length / sampleRate > 600 || channels < 1 || channels > 2)
        return result;

    juce::ARAAudioSourceReader reader(source);
    if (!reader.isValid()) return result;
    constexpr int block = 4096;
    juce::AudioBuffer<float> buffer(static_cast<int>(channels), block);
    int channel = 0;
    if (channels == 2)
    {
        double energy[2] = {};
        const auto limit = std::min<juce::int64>(length, static_cast<juce::int64>(std::llround(3 * sampleRate)));
        for (juce::int64 pos = 0; pos < limit; pos += block)
        {
            const int count = static_cast<int>(std::min<juce::int64>(block, limit - pos));
            if (!reader.read(&buffer, 0, count, pos, true, true)) return {};
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < count; ++i)
                    energy[c] += static_cast<double>(buffer.getSample(c, i)) * buffer.getSample(c, i);
        }
        channel = energy[1] > energy[0] ? 1 : 0;
    }

    mx_tune engine(juce::roundToInt(sampleRate));
    engine.enable_track(true);
    for (juce::int64 pos = 0; pos < length; pos += block)
    {
        const int count = static_cast<int>(std::min<juce::int64>(block, length - pos));
        if (!reader.read(&buffer, 0, count, pos, true, true)) return {};
        engine.scan(buffer.getReadPointer(channel), count, static_cast<float>(pos / sampleRate));
    }
    result.duration = static_cast<float>(length / sampleRate);
    for (const auto& entry : engine.get_manual_tune().get_inpitch(0.0f, result.duration))
        result.contour.push_back({entry.second, entry.first.pitch, entry.first.conf});
    result.transients = engine.get_scan_transients();
    return result;
}

class Renderer final : public juce::ARAPlaybackRenderer
{
public:
    using ARAPlaybackRenderer::ARAPlaybackRenderer;

    void prepareToPlay(double rate, int blockSize, int channels, juce::AudioProcessor::ProcessingPrecision,
                       AlwaysNonRealtime) override
    {
        releaseResources();
        sampleRate = 0;
        if (!std::isfinite(rate) || rate < 8000 || rate > 192000 || channels < 1 || channels > 2)
            return;
        sampleRate = rate;
        maxBlock = std::max(1, blockSize);
        numChannels = channels;
        thread.startThread();
        for (auto* region : getPlaybackRegions())
        {
            auto* source = region->getAudioModification()->getAudioSource();
            if (readers.count(source)) continue;
            const double sourceRate = source->getSampleRate();
            if (!std::isfinite(sourceRate) || sourceRate < 8000 || sourceRate > 192000 || source->getChannelCount() < 1
                || source->getChannelCount() > 2 || !source->isSampleAccessEnabled())
                continue;
            auto reader = std::make_unique<juce::ARAAudioSourceReader>(source);
            if (!reader->isValid()) continue;
            const int scratchSize = static_cast<int>(std::ceil(maxBlock * sourceRate / rate)) + 4;
            auto buffered = std::make_unique<juce::BufferingAudioReader>(reader.release(), thread,
                std::max(scratchSize * 4, static_cast<int>(sourceRate * 2)));
            auto state = std::make_unique<Source>();
            state->rate = sourceRate;
            state->reader = std::move(buffered);
            state->scratch.setSize(static_cast<int>(source->getChannelCount()), scratchSize);
            readers.emplace(source, std::move(state));
        }
    }

    void releaseResources() override
    {
        readers.clear();
        thread.stopThread(5000);
    }

    bool processBlock(juce::AudioBuffer<float>& buffer, juce::AudioProcessor::Realtime realtime,
                      const juce::AudioPlayHead::PositionInfo& position) noexcept override
    {
        buffer.clear();
        if (!position.getIsPlaying() || sampleRate <= 0) return true;
        const auto time = position.getTimeInSeconds();
        if (!time.hasValue()) return false;
        const double blockTime = *time;
        bool success = true;
        for (auto* region : getPlaybackRegions())
        {
            auto* source = region->getAudioModification()->getAudioSource();
            const auto found = readers.find(source);
            const double begin = region->getStartInPlaybackTime();
            const double end = begin + region->getDurationInPlaybackTime();
            if (blockTime >= end || blockTime + buffer.getNumSamples() / sampleRate <= begin) continue;
            if (found == readers.end() || region->isTimestretchEnabled()) { success = false; continue; }
            auto& state = *found->second;
            state.reader->setReadTimeout(realtime == juce::AudioProcessor::Realtime::yes ? 0 : 1000);
            for (int offset = 0; offset < buffer.getNumSamples(); offset += maxBlock)
            {
                const int size = std::min(maxBlock, buffer.getNumSamples() - offset);
                int first = 0, last = size;
                while (first < last && blockTime + (offset + first) / sampleRate < begin) ++first;
                while (last > first && blockTime + (offset + last - 1) / sampleRate >= end) --last;
                if (first == last) continue;
                const double sourceTime = region->getStartInAudioModificationTime()
                    + blockTime + (offset + first) / sampleRate - begin;
                const double startSample = sourceTime * state.rate;
                const auto readStart = static_cast<juce::int64>(std::floor(startSample));
                const double ratio = state.rate / sampleRate;
                const int readCount = static_cast<int>(std::floor(startSample - readStart + (last - first - 1) * ratio)) + 2;
                if (readStart < 0 || readCount > state.scratch.getNumSamples()
                    || !state.reader->read(&state.scratch, 0, readCount, readStart, true, true))
                { success = false; continue; }
                for (int i = first; i < last; ++i)
                {
                    const double p = startSample - readStart + (i - first) * ratio;
                    const int index = static_cast<int>(p);
                    const float fraction = static_cast<float>(p - index);
                    for (int c = 0; c < std::min(numChannels, buffer.getNumChannels()); ++c)
                    {
                        const int sourceChannel = std::min(c, state.scratch.getNumChannels() - 1);
                        const float a = state.scratch.getSample(sourceChannel, index);
                        const float b = state.scratch.getSample(sourceChannel, index + 1);
                        buffer.addSample(c, offset + i, a + fraction * (b - a));
                    }
                }
            }
        }
        return success;
    }

private:
    struct Source
    {
        double rate = 0;
        std::unique_ptr<juce::BufferingAudioReader> reader;
        juce::AudioBuffer<float> scratch;
    };
    juce::TimeSliceThread thread {"MXTune ARA read ahead"};
    std::map<juce::ARAAudioSource*, std::unique_ptr<Source>> readers;
    double sampleRate = 0;
    int maxBlock = 1, numChannels = 0;
};

juce::ValueTree pack(const clip_analysis& analysis)
{
    juce::ValueTree tree("analysis");
    tree.setProperty("duration", analysis.duration, nullptr);
    for (const auto& frame : analysis.contour)
    {
        juce::ValueTree p("p");
        p.setProperty("time", frame.time, nullptr);
        p.setProperty("pitch", frame.pitch, nullptr);
        p.setProperty("confidence", frame.confidence, nullptr);
        tree.appendChild(p, nullptr);
    }
    for (double time : analysis.transients)
    {
        juce::ValueTree p("t");
        p.setProperty("time", time, nullptr);
        tree.appendChild(p, nullptr);
    }
    return tree;
}

clip_analysis unpack(const juce::ValueTree& tree)
{
    clip_analysis result;
    if (!tree.hasType("analysis")) return result;
    result.duration = static_cast<float>(static_cast<double>(tree.getProperty("duration", 0.0)));
    if (!std::isfinite(result.duration) || result.duration <= 0 || result.duration > 600) return {};
    for (int i = 0; i < tree.getNumChildren(); ++i)
    {
        const auto p = tree.getChild(i);
        const double time = p.getProperty("time", -1.0);
        if (!std::isfinite(time) || time < 0 || time >= result.duration) return {};
        if (p.hasType("p"))
        {
            const float pitch = static_cast<float>(static_cast<double>(p.getProperty("pitch", 0.0)));
            const float confidence = static_cast<float>(static_cast<double>(p.getProperty("confidence", 0.0)));
            if (!std::isfinite(pitch) || pitch < -48 || pitch > 39 || !std::isfinite(confidence)
                || confidence < 0 || confidence > 1 || (!result.contour.empty() && time <= result.contour.back().time))
                return {};
            result.contour.push_back({static_cast<float>(time), pitch, confidence});
        }
        else if (p.hasType("t")) result.transients.push_back(time);
    }
    return result;
}

class Document final : public juce::ARADocumentControllerSpecialisation
{
public:
    using ARADocumentControllerSpecialisation::ARADocumentControllerSpecialisation;

protected:
    juce::ARAAudioModification* doCreateAudioModification(juce::ARAAudioSource* source,
        ARA::ARAAudioModificationHostRef ref, const juce::ARAAudioModification* clone) noexcept override
    {
        auto* modification = new Modification(source, ref, clone);
        if (clone) modification->analysis = static_cast<const Modification*>(clone)->analysis;
        else if (auto found = scans.find(source); found != scans.end()) modification->analysis = found->second;
        return modification;
    }
    juce::ARAPlaybackRenderer* doCreatePlaybackRenderer() noexcept override
    { return new Renderer(getDocumentController()); }
    juce::ARAEditorView* doCreateEditorView() noexcept override
    { return new EditorView(getDocumentController()); }

    void didEnableAudioSourceSamplesAccess(juce::ARAAudioSource* source, bool enable) override
    {
        if (!enable) return;
        auto analysis = scan_source(source);
        if (analysis.contour.empty()) return;
        scans[source] = analysis;
        for (auto* modification : source->getAudioModifications<Modification>())
            if (modification->analysis.contour.empty()) modification->analysis = analysis;
    }
    void doUpdateAudioSourceContent(juce::ARAAudioSource* source, juce::ARAContentUpdateScopes) override
    {
        scans.erase(source);
        for (auto* modification : source->getAudioModifications<Modification>()) modification->analysis = {};
        if (source->isSampleAccessEnabled()) didEnableAudioSourceSamplesAccess(source, true);
    }
    void willDestroyAudioSource(juce::ARAAudioSource* source) override { scans.erase(source); }

    bool doStoreObjectsToStream(juce::ARAOutputStream& output, const juce::ARAStoreObjectsFilter* filter) noexcept override
    {
        const auto& mods = filter->getAudioModificationsToStore<Modification>();
        if (!output.writeInt(static_cast<int>(mods.size()))) return false;
        for (auto* mod : mods)
        {
            juce::MemoryOutputStream bytes;
            pack(mod->analysis).writeToStream(bytes);
            if (!output.writeString(mod->getPersistentID()) || !output.writeInt(static_cast<int>(bytes.getDataSize()))
                || !output.write(bytes.getData(), bytes.getDataSize())) return false;
        }
        return true;
    }

    bool doRestoreObjectsFromStream(juce::ARAInputStream& input, const juce::ARARestoreObjectsFilter* filter) noexcept override
    {
        const int count = input.readInt();
        if (count < 0 || count > 100000) return false;
        for (int i = 0; i < count; ++i)
        {
            const auto id = input.readString();
            const int size = input.readInt();
            if (size <= 0 || size > 64 * 1024 * 1024) return false;
            juce::MemoryBlock bytes;
            if (input.readIntoMemoryBlock(bytes, size) != size) return false;
            auto* mod = filter->getAudioModificationToRestoreStateWithID<Modification>(id.getCharPointer());
            if (mod) mod->analysis = unpack(juce::ValueTree::readFromData(bytes.getData(), bytes.getSize()));
        }
        return !input.failed();
    }

private:
    std::map<juce::ARAAudioSource*, clip_analysis> scans;
};
}

const ARA::ARAFactory* JUCE_CALLTYPE createARAFactory()
{
    return juce::ARADocumentControllerSpecialisation::createARAFactory<Document>();
}

bool get_ara_selection_analysis(juce::ARAEditorView* view, clip_analysis& analysis, float& start)
{
    auto* editor = dynamic_cast<EditorView*>(view);
    auto* region = editor ? editor->region() : nullptr;
    if (!region || region->isTimestretchEnabled()) return false;
    const auto& source = region->getAudioModification<Modification>()->analysis;
    const double begin = region->getStartInAudioModificationTime();
    const double end = begin + region->getDurationInAudioModificationTime();
    const double playbackStart = region->getStartInPlaybackTime();
    if (!std::isfinite(playbackStart) || playbackStart < 0.0
        || !slice_clip_analysis(source, begin, end, analysis)) return false;
    start = static_cast<float>(playbackStart);
    return true;
}

#endif
