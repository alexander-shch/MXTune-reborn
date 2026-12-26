#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include "PluginProcessor.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <atomic>
#include <thread>
#include <vector>

namespace {
constexpr double pi = 3.14159265358979323846;

std::shared_ptr<manual_tune::tune_node> make_note(float begin, float end, float pitch)
{
    auto note = std::make_shared<manual_tune::tune_node>();
    note->is_manual = true;
    note->time_start = begin;
    note->time_end = end;
    note->pitch_start = pitch;
    note->pitch_end = pitch + 0.25f;
    note->attack = 0.02f;
    note->release = 0.03f;
    note->amount = 0.8f;
    return note;
}
}

TEST_CASE("Plugin parameters convert host values and reject non-finite updates", "[plugin][parameter]")
{
    PluginParameter p("Reference", 440.0f, 430.0f, 450.0f, false);
    REQUIRE(p.getDefaultValue() == Catch::Approx(0.5f));
    for (float value : {430.0f, 432.0f, 440.0f, 449.0f, 450.0f})
        REQUIRE(p.fromNormalized(p.toNormalized(value)) == Catch::Approx(value));
    p.setValue(0.25f);
    p.setValue(std::numeric_limits<float>::quiet_NaN());
    p.setValue(std::numeric_limits<float>::infinity());
    REQUIRE(p.getValue() == 0.25f);
    p.setValue(-2.0f);
    REQUIRE(p.getValue() == 0.0f);
    p.setValue(2.0f);
    REQUIRE(p.getValue() == 1.0f);

    PluginParameter toggle("Enabled", 1.0f, 0.0f, 1.0f, true);
    REQUIRE(toggle.isBoolean());
    REQUIRE(toggle.getNumSteps() == 2);
    toggle.setValue(0.49f);
    REQUIRE(toggle.getValue() == 0.0f);
    toggle.setValue(0.5f);
    REQUIRE(toggle.getValue() == 1.0f);
}

TEST_CASE("Processor state restores parameters, notes, pitch and misc", "[plugin][state]")
{
    MXTuneAudioProcessor original;
    original.set_parameter(MXTuneAudioProcessor::PARAMETER_ID_AFREQ, 432.0f);
    original.set_parameter(MXTuneAudioProcessor::PARAMETER_ID_AT_AMOUNT, 0.37f);
    original.set_parameter(MXTuneAudioProcessor::PARAMETER_ID_ENABLE_AUTOTUNE, 1.0f);
    original.set_parameter(MXTuneAudioProcessor::PARAMETER_ID_SFT_ALG, 3.0f);
    original.set_misc_param("delay=23\nmidi.record=1\n");
    auto note = make_note(0.1f, 0.8f, 3.0f);
    original.get_manual_tune().add_tune(note);
    original.get_manual_tune().set_inpitch(0.1f, 0.8f, {2.75f, 0.95f});

    juce::MemoryBlock state;
    original.getStateInformation(state);
    REQUIRE(state.getSize() > 0);

    MXTuneAudioProcessor restored;
    auto stale = make_note(1.0f, 1.5f, 7.0f);
    restored.get_manual_tune().add_tune(stale);
    restored.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    REQUIRE(restored.get_parameter(MXTuneAudioProcessor::PARAMETER_ID_AFREQ) == Catch::Approx(432.0f));
    REQUIRE(restored.get_parameter(MXTuneAudioProcessor::PARAMETER_ID_AT_AMOUNT) == Catch::Approx(0.37f));
    REQUIRE(restored.get_parameter(MXTuneAudioProcessor::PARAMETER_ID_ENABLE_AUTOTUNE) == 1.0f);
    REQUIRE(restored.get_parameter(MXTuneAudioProcessor::PARAMETER_ID_SFT_ALG) == 3.0f);
    REQUIRE(restored.get_misc_param() == original.get_misc_param());
    auto restoredNote = restored.get_manual_tune().get_tune(0.4f);
    REQUIRE(restoredNote != nullptr);
    REQUIRE(restoredNote->is_manual);
    REQUIRE(restoredNote->pitch_start == Catch::Approx(3.0f));
    REQUIRE(restoredNote->pitch_end == Catch::Approx(3.25f));
    REQUIRE(restoredNote->amount == Catch::Approx(0.8f));
    REQUIRE(restored.get_manual_tune().get_tune(1.2f) == nullptr);
    REQUIRE(restored.get_manual_tune().get_inpitch(0.4f).pitch == Catch::Approx(2.75f));
    REQUIRE(restored.get_manual_tune().get_inpitch(0.4f).conf == Catch::Approx(0.95f));
}

TEST_CASE("Invalid state leaves the current session intact", "[plugin][state][regression]")
{
    MXTuneAudioProcessor processor;
    processor.set_parameter(MXTuneAudioProcessor::PARAMETER_ID_AFREQ, 435.0f);
    auto note = make_note(0.1f, 0.6f, -2.0f);
    processor.get_manual_tune().add_tune(note);
    for (const char* invalid : {"", "not a state", "{", "{}", "{\"inpitch\":{},\"tune\":[]}"})
    {
        processor.setStateInformation(invalid, static_cast<int>(std::char_traits<char>::length(invalid)));
        REQUIRE(processor.get_parameter(MXTuneAudioProcessor::PARAMETER_ID_AFREQ) == Catch::Approx(435.0f));
        REQUIRE(processor.get_manual_tune().get_tune(0.3f) != nullptr);
    }
    auto second = make_note(0.8f, 1.1f, 4.0f);
    processor.get_manual_tune().add_tune(second);
    processor.get_manual_tune().undo();
    REQUIRE(processor.get_manual_tune().get_tune(0.9f) == nullptr);
    REQUIRE(processor.get_manual_tune().get_tune(0.3f) != nullptr);
}

TEST_CASE("Legacy JSON state remains readable", "[plugin][state][legacy]")
{
    MXTuneAudioProcessor processor;
    const char* json = R"({"inpitch":[{"pitch":1.5,"conf":0.95,"time":0.1},{"pitch":1.5,"conf":0.95,"time":0.7}],"tune":[{"is_manual":true,"time_start":0.1,"time_end":0.7,"pitch_start":2,"pitch_end":2,"attack":0.02,"release":0.03,"amount":0.8}],"misc":"delay=12"})";
    processor.setStateInformation(json, static_cast<int>(std::char_traits<char>::length(json)));
    auto note = processor.get_manual_tune().get_tune(0.4f);
    REQUIRE(note != nullptr);
    REQUIRE(note->is_manual);
    REQUIRE(note->pitch_start == Catch::Approx(2.0f));
    REQUIRE(processor.get_manual_tune().get_inpitch(0.4f).pitch == Catch::Approx(1.5f));
    REQUIRE(processor.get_misc_param() == "delay=12");
}

TEST_CASE("Stereo processing keeps channels independent and bypass is transparent", "[plugin][audio]")
{
    MXTuneAudioProcessor first, second;
    first.set_parameter(MXTuneAudioProcessor::PARAMETER_ID_SFT_ALG, 3.0f);
    second.set_parameter(MXTuneAudioProcessor::PARAMETER_ID_SFT_ALG, 3.0f);
    first.prepareToPlay(48000, 256);
    second.prepareToPlay(48000, 256);
    juce::MidiBuffer midiA, midiB;
    double leftEnergy = 0, rightEnergy = 0;
    for (int block = 0; block < 64; ++block)
    {
        juce::AudioBuffer<float> a(2, 256), b(2, 256);
        for (int i = 0; i < 256; ++i)
        {
            const int sample = block * 256 + i;
            const float left = 0.3f * std::sin(2 * pi * 440 * sample / 48000);
            a.setSample(0, i, left);
            b.setSample(0, i, left);
            a.setSample(1, i, 0.2f * std::sin(2 * pi * 660 * sample / 48000));
            b.setSample(1, i, 0.0f);
        }
        first.processBlock(a, midiA);
        second.processBlock(b, midiB);
        for (int i = 0; i < 256; ++i)
        {
            REQUIRE(std::isfinite(a.getSample(0, i)));
            REQUIRE(std::isfinite(a.getSample(1, i)));
            REQUIRE(a.getSample(0, i) == Catch::Approx(b.getSample(0, i)).margin(0.00001f));
            leftEnergy += a.getSample(0, i) * a.getSample(0, i);
            rightEnergy += a.getSample(1, i) * a.getSample(1, i);
        }
    }
    REQUIRE(leftEnergy > 1.0);
    REQUIRE(rightEnergy > 1.0);
    juce::AudioBuffer<float> bypass(2, 64);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < 64; ++i)
            bypass.setSample(c, i, (c + 1) * (i - 32) / 64.0f);
    juce::AudioBuffer<float> expected;
    expected.makeCopyOf(bypass);
    first.processBlockBypassed(bypass, midiA);
    first.report_latency_samples(); // Host notifications are delivered off the audio thread.
    REQUIRE(first.getLatencySamples() == 0);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < 64; ++i)
            REQUIRE(bypass.getSample(c, i) == expected.getSample(c, i));
}

TEST_CASE("Host parameter changes are applied at the next block boundary", "[plugin][threading][automation]")
{
    MXTuneAudioProcessor processor;
    processor.prepareToPlay(48000, 128);
    const auto oldDetector = processor.get_mt_tune()->get_detector_type();
    const auto oldShifter = processor.get_mt_tune()->get_shifter_type();
    const int nextDetector = (oldDetector + 1) % 3;
    const int nextShifter = (oldShifter + 1) % 4;
    processor.set_parameter(MXTuneAudioProcessor::PARAMETER_ID_DET_ALG, static_cast<float>(nextDetector));
    processor.set_parameter(MXTuneAudioProcessor::PARAMETER_ID_SFT_ALG, static_cast<float>(nextShifter));
    REQUIRE(processor.get_mt_tune()->get_detector_type() == oldDetector);
    REQUIRE(processor.get_mt_tune()->get_shifter_type() == oldShifter);
    juce::AudioBuffer<float> audio(2, 128);
    audio.clear();
    juce::MidiBuffer midi;
    processor.processBlock(audio, midi);
    REQUIRE(processor.get_mt_tune()->get_detector_type() == nextDetector);
    REQUIRE(processor.get_mt_tune()->get_shifter_type() == nextShifter);
}

TEST_CASE("Concurrent automation and processing use prepared algorithms", "[plugin][threading][automation][stress]")
{
    MXTuneAudioProcessor processor;
    processor.prepareToPlay(48000, 64);
    std::atomic<bool> start {false}, invalid {false};
    std::thread automation([&]
    {
        while (!start.load(std::memory_order_acquire)) std::this_thread::yield();
        for (int i = 0; i < 2000; ++i)
        {
            processor.set_parameter(MXTuneAudioProcessor::PARAMETER_ID_DET_ALG, static_cast<float>(i % 3));
            processor.set_parameter(MXTuneAudioProcessor::PARAMETER_ID_SFT_ALG, static_cast<float>(i % 4));
            processor.set_parameter(MXTuneAudioProcessor::PARAMETER_ID_AT_AMOUNT, (i % 100) / 100.0f);
            processor.set_parameter(MXTuneAudioProcessor::PARAMETER_ID_VTHRESH, (i % 10) / 10.0f);
        }
    });
    juce::AudioBuffer<float> audio(2, 64);
    juce::MidiBuffer midi;
    start.store(true, std::memory_order_release);
    for (int block = 0; block < 2000; ++block)
    {
        for (int i = 0; i < 64; ++i)
        {
            const float sample = 0.1f * std::sin(2 * pi * 220 * (block * 64 + i) / 48000);
            audio.setSample(0, i, sample);
            audio.setSample(1, i, sample);
        }
        processor.processBlock(audio, midi);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 64; ++i)
                if (!std::isfinite(audio.getSample(c, i))) invalid.store(true);
    }
    automation.join();
    REQUIRE_FALSE(invalid.load());
    audio.clear();
    processor.processBlock(audio, midi);
    REQUIRE(processor.get_mt_tune()->get_detector_type() == 1);
    REQUIRE(processor.get_mt_tune()->get_shifter_type() == 3);
}

TEST_CASE("Misc settings are installed at block boundaries", "[plugin][threading][settings]")
{
    MXTuneAudioProcessor processor;
    processor.prepareToPlay(48000, 128);
    processor.set_parameter(MXTuneAudioProcessor::PARAMETER_ID_SFT_ALG, 3.0f);
    juce::AudioBuffer<float> audio(2, 128);
    juce::MidiBuffer midi;
    audio.clear();
    processor.processBlock(audio, midi);
    const auto original = processor.get_mt_tune()->get_latency();
    processor.set_misc_param("delay=23\nst.sequence_ms=32\n");
    REQUIRE(processor.get_mt_tune()->get_latency() == original);
    processor.processBlock(audio, midi);
    REQUIRE(processor.get_mt_tune()->get_latency() == Catch::Approx(original + 23));
    processor.report_latency_samples();
    processor.set_misc_param("delay=41\nst.sequence_ms=24\n");
    processor.set_parameter(MXTuneAudioProcessor::PARAMETER_ID_SFT_ALG, 1.0f);
    processor.processBlock(audio, midi);
    REQUIRE(processor.get_mt_tune()->get_shifter_type() == 1);
    REQUIRE(std::isfinite(processor.get_mt_tune()->get_latency()));
}

TEST_CASE("Switching prepared algorithms does not replay old audio", "[plugin][engine][threading][automation]")
{
    constexpr int rate = 48000, count = 8192;
    std::vector<float> input(count), output(count), silence(count, 0.0f);
    for (int i = 0; i < count; ++i)
        input[i] = 0.25f * std::sin(2 * pi * 220 * i / rate);
    mx_tune engine(rate);
    engine.prepare_realtime_algorithms();
    for (int algorithm = 0; algorithm < 4; ++algorithm)
    {
        engine.set_shifter(algorithm);
        engine.run(input.data(), output.data(), count);
        engine.set_shifter((algorithm + 1) % 4);
        engine.run(silence.data(), output.data(), count);
        engine.set_shifter(algorithm);
        engine.run(silence.data(), output.data(), count);
        for (float sample : output) REQUIRE(std::abs(sample) < 0.00001f);
    }
    engine.set_detector(0);
    engine.run(input.data(), output.data(), count);
    engine.set_detector(1);
    engine.run(silence.data(), output.data(), 4096);
    engine.set_detector(0);
    engine.run(silence.data(), output.data(), 4096);
    REQUIRE(engine.get_conf() == 0.0f);
}

TEST_CASE("Consecutive settings updates retain delay without a message loop", "[plugin][threading][settings]")
{
    MXTuneAudioProcessor processor;
    processor.prepareToPlay(48000, 128);
    juce::AudioBuffer<float> audio(2, 128);
    juce::MidiBuffer midi;
    audio.clear();
    const auto initial = processor.get_mt_tune()->get_latency();
    processor.set_misc_param("delay=37\n");
    processor.set_misc_param("st.sequence_ms=32\n");
    processor.processBlock(audio, midi);
    REQUIRE(processor.get_mt_tune()->get_latency() == Catch::Approx(initial + 37));
    processor.set_misc_param("delay=53\n");
    processor.processBlock(audio, midi);
    REQUIRE(processor.get_mt_tune()->get_latency() == Catch::Approx(initial + 53));
    processor.prepareToPlay(96000, 128);
    REQUIRE(processor.get_mt_tune()->get_latency() >= 53);
}

TEST_CASE("Snapping while stopped uses the latest host scale", "[plugin][threading][editor]")
{
    MXTuneAudioProcessor processor;
    for (int i = 0; i < 12; ++i)
        processor.set_parameter(MXTuneAudioProcessor::PARAMETER_ID_A + i, i == 0 ? 1.0f : 0.0f);
    processor.get_manual_tune().set_inpitch(0.1f, 0.5f, {2.1f, 0.99f});
    processor.snap_key(0.05f, 0.02f, 0.0f, 0.0f, 1.0f);
    auto note = processor.get_manual_tune().get_tune(0.3f);
    REQUIRE(note != nullptr);
    REQUIRE(note->pitch_start == Catch::Approx(0.0f).margin(0.1f));
}

TEST_CASE("Sample rate changes preserve MIDI event timing", "[plugin][engine][sample-rate]")
{
    mx_tune engine(44100);
    engine.enable_track(true);
    for (int rate : {44100, 48000, 96000, 44100})
    {
        CAPTURE(rate);
        engine.set_sample_rate(rate);
        engine.clear_note();
        mx_tune::midi_msg_node on, off;
        on.msg.note_on(1, 69);
        on.sample_position = rate / 10;
        off.msg.note_off(1, 69);
        off.sample_position = rate / 5;
        engine.record_midi_to_note(rate, 0.0f, {on, off});
        auto note = engine.get_manual_tune().get_tune(0.15f);
        REQUIRE(note != nullptr);
        REQUIRE(note->time_start == Catch::Approx(0.1f).margin(0.0001f));
        REQUIRE(note->time_end == Catch::Approx(0.2f).margin(0.0001f));
        REQUIRE(note->pitch_start == 0.0f);
    }
}

TEST_CASE("Detectors track reference tones across sample rates", "[plugin][engine][detector]")
{
    for (int rate : {44100, 48000, 96000})
    {
        for (unsigned detector : {mx_tune::DETECTOR_TYPE_YIN_FAST, mx_tune::DETECTOR_TYPE_YIN})
        {
            CAPTURE(rate, detector);
            mx_tune engine(rate);
            engine.set_detector(detector);
            std::vector<float> input(256), output(256);
            for (int offset = 0; offset < rate / 2; offset += 256)
            {
                for (int i = 0; i < 256; ++i)
                    input[i] = 0.5f * std::sin(2 * pi * 220 * (offset + i) / rate);
                engine.run(input.data(), output.data(), 256, static_cast<float>(offset) / rate);
            }
            REQUIRE(engine.get_conf() > 0.9f);
            REQUIRE(engine.get_inpitch() == Catch::Approx(-12.0f).margin(0.2f));
        }
    }
}

TEST_CASE("Host parameter indices and normalized values survive a state round trip", "[plugin][parameter][state][compatibility]")
{
    static const char* names[] = {
        "Snap", "Default Attack", "Default Release", "Default Amount", "Auto Tune Amount",
        "Auto Tune Smooth", "Enable AutoTune", "Enable Track", "Key", "Key Type",
        "A", "Bb", "B", "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab",
        "detection algorithm ", "shifter algorithm ", "conf thresh", "snap min length",
        "snap max interval", "afreq", "detector gate", "detector min freq", "detector max freq",
        "Drift Correction", "Vibrato Preservation"
    };
    static_assert(sizeof(names) / sizeof(*names) == MXTuneAudioProcessor::PARAMETER_ID_NUM);
    MXTuneAudioProcessor original, restored;
    const auto& parameters = original.getParameters();
    REQUIRE(parameters.size() == MXTuneAudioProcessor::PARAMETER_ID_NUM);
    for (int i = 0; i < parameters.size(); ++i)
    {
        CAPTURE(i);
        REQUIRE(parameters[i]->getName(100) == names[i]);
        parameters[i]->setValueNotifyingHost(i % 2 == 0 ? 0.25f : 0.75f);
    }
    juce::MemoryBlock state;
    original.getStateInformation(state);
    restored.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    for (int i = 0; i < parameters.size(); ++i)
    {
        CAPTURE(i);
        REQUIRE(restored.getParameters()[i]->getValue() == Catch::Approx(parameters[i]->getValue()).margin(0.00001f));
    }
}

TEST_CASE("Every shifter processes finite stereo audio across block sizes", "[plugin][audio][shifters]")
{
    for (int algorithm : {0, 1, 2, 3})
    {
        CAPTURE(algorithm);
        MXTuneAudioProcessor processor;
        processor.set_parameter(MXTuneAudioProcessor::PARAMETER_ID_SFT_ALG, static_cast<float>(algorithm));
        processor.set_parameter(MXTuneAudioProcessor::PARAMETER_ID_ENABLE_AUTOTUNE, 1.0f);
        processor.prepareToPlay(48000, 512);
        juce::MidiBuffer midi;
        double leftEnergy = 0, rightEnergy = 0;
        bool finite = true;
        int offset = 0;
        const int sizes[] = {1, 17, 64, 257, 1024};
        for (int block = 0; offset < 32768; ++block)
        {
            const int count = std::min(sizes[block % 5], 32768 - offset);
            juce::AudioBuffer<float> audio(2, count);
            for (int i = 0; i < count; ++i)
            {
                const double t = (offset + i) / 48000.0;
                audio.setSample(0, i, 0.25f * std::sin(2 * pi * 440 * t));
                audio.setSample(1, i, 0.20f * std::sin(2 * pi * 660 * t));
            }
            processor.processBlock(audio, midi);
            for (int i = 0; i < count; ++i)
            {
                const float l = audio.getSample(0, i), r = audio.getSample(1, i);
                finite = finite && std::isfinite(l) && std::isfinite(r);
                if (offset + i > 8192) { leftEnergy += l * l; rightEnergy += r * r; }
            }
            offset += count;
        }
        REQUIRE(finite);
        REQUIRE(leftEnergy > 1.0);
        REQUIRE(rightEnergy > 1.0);
        REQUIRE(processor.getLatencySamples() >= 0);
        processor.releaseResources();
    }
}

TEST_CASE("A released binary state fixture remains readable", "[plugin][state][compatibility]")
{
    const juce::File fixture(juce::String(MXTUNE_TEST_FIXTURE_DIR) + "/state-v2.0.1.b64");
    REQUIRE(fixture.existsAsFile());
    juce::MemoryBlock state;
    REQUIRE(state.fromBase64Encoding(fixture.loadFileAsString().trim()));
    MXTuneAudioProcessor processor;
    processor.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    REQUIRE(processor.get_parameter(MXTuneAudioProcessor::PARAMETER_ID_AFREQ) == Catch::Approx(432.0f));
    REQUIRE(processor.get_parameter(MXTuneAudioProcessor::PARAMETER_ID_AT_AMOUNT) == Catch::Approx(0.37f));
    REQUIRE(processor.get_parameter(MXTuneAudioProcessor::PARAMETER_ID_ENABLE_AUTOTUNE) == 1.0f);
    REQUIRE(processor.get_misc_param() == "delay=23");
    auto note = processor.get_manual_tune().get_tune(0.4f);
    REQUIRE(note != nullptr);
    REQUIRE(note->is_manual);
    REQUIRE(note->pitch_start == Catch::Approx(3.0f));
    REQUIRE(note->pitch_end == Catch::Approx(3.25f));
    REQUIRE(processor.get_manual_tune().get_inpitch(0.4f).pitch == Catch::Approx(2.75f));
}

TEST_CASE("Automatic correction moves a detected tone to the selected note", "[plugin][audio][autotune]")
{
    MXTuneAudioProcessor processor;
    processor.set_parameter(MXTuneAudioProcessor::PARAMETER_ID_SFT_ALG, 3.0f);
    processor.set_parameter(MXTuneAudioProcessor::PARAMETER_ID_AT_AMOUNT, 1.0f);
    processor.set_parameter(MXTuneAudioProcessor::PARAMETER_ID_AT_SMOOTH, 0.0f);
    for (int i = 0; i < 12; ++i)
        processor.set_parameter(MXTuneAudioProcessor::PARAMETER_ID_A + i, i == 0 ? 1.0f : 0.0f);
    processor.set_parameter(MXTuneAudioProcessor::PARAMETER_ID_ENABLE_AUTOTUNE, 1.0f);
    processor.prepareToPlay(48000, 256);
    juce::MidiBuffer midi;
    double targetReal = 0, targetImag = 0, inputReal = 0, inputImag = 0;
    for (int offset = 0; offset < 48000; offset += 256)
    {
        const int count = std::min(256, 48000 - offset);
        juce::AudioBuffer<float> audio(2, count);
        for (int i = 0; i < count; ++i)
        {
            const float sample = 0.4f * std::sin(2 * pi * 450 * (offset + i) / 48000);
            audio.setSample(0, i, sample);
            audio.setSample(1, i, sample);
        }
        processor.processBlock(audio, midi);
        for (int i = 0; i < count; ++i)
        {
            if (offset + i < 24000) continue;
            const double t = (offset + i) / 48000.0;
            const double value = audio.getSample(0, i);
            targetReal += value * std::cos(2 * pi * 440 * t);
            targetImag += value * std::sin(2 * pi * 440 * t);
            inputReal += value * std::cos(2 * pi * 450 * t);
            inputImag += value * std::sin(2 * pi * 450 * t);
        }
    }
    const double targetEnergy = targetReal * targetReal + targetImag * targetImag;
    const double inputEnergy = inputReal * inputReal + inputImag * inputImag;
    REQUIRE(targetEnergy > 10.0);
    REQUIRE(targetEnergy > 3.0 * inputEnergy);
}

TEST_CASE("Automatic correction waits for a confident pitch estimate", "[plugin][audio][autotune][voicing]")
{
    mx_tune corrected(48000), reference(48000);
    corrected.set_shifter(mx_tune::SHIFTER_TYPE_SMB);
    reference.set_shifter(mx_tune::SHIFTER_TYPE_SMB);
    int scale[12] = {1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
    corrected.set_at_note(scale);
    corrected.set_at_amount(1.0f);
    corrected.set_at_smooth(0.0f);
    corrected.enable_auto_tune(true);
    reference.enable_auto_tune(false);
    // An unreachable threshold makes every detector frame unvoiced.
    corrected.set_conf_shift_thresh(2.0f);
    reference.set_conf_shift_thresh(2.0f);

    double unvoicedDifference = 0.0, voicedDifference = 0.0;
    for (int offset = 0; offset < 48000; offset += 256)
    {
        if (offset >= 24000 && offset < 24256)
        {
            corrected.set_conf_shift_thresh(0.9f);
            reference.set_conf_shift_thresh(0.9f);
        }
        float input[256], a[256], b[256];
        const int count = std::min(256, 48000 - offset);
        for (int i = 0; i < count; ++i)
            input[i] = 0.4f * std::sin(2 * pi * 450 * (offset + i) / 48000);
        corrected.run(input, a, count, offset / 48000.0f);
        reference.run(input, b, count, offset / 48000.0f);
        for (int i = 0; i < count; ++i)
        {
            const double delta = a[i] - b[i];
            if (offset + i < 24000) unvoicedDifference += delta * delta;
            if (offset + i > 36000) voicedDifference += delta * delta;
        }
    }
    REQUIRE(unvoicedDifference < 0.000001);
    REQUIRE(voicedDifference > 1.0);
    REQUIRE(corrected.get_conf() >= 0.9f);
}

TEST_CASE("Offline scans match live detection without changing source samples", "[plugin][engine][scan]")
{
    for (int rate : {44100, 48000, 96000})
    {
        CAPTURE(rate);
        mx_tune scanned(rate), live(rate);
        scanned.enable_track(true);
        live.enable_track(true);
        live.set_shifter(mx_tune::SHIFTER_TYPE_SMB);
        const int length = rate / 2;
        std::vector<float> input(length), original(length), output(1024);
        for (int i = 0; i < length; ++i)
        {
            const double frequency = i < rate / 4 ? 220.0 : 261.6256;
            input[i] = 0.4f * std::sin(2 * pi * frequency * i / rate);
        }
        original = input;
        const int sizes[] = {17, 256, 1024, 63};
        for (int offset = 0, block = 0; offset < length; ++block)
        {
            const int count = std::min(sizes[block % 4], length - offset);
            scanned.scan(input.data() + offset, count, static_cast<float>(offset) / rate);
            live.run(input.data() + offset, output.data(), count, static_cast<float>(offset) / rate);
            offset += count;
        }
        REQUIRE(input == original);
        REQUIRE(scanned.get_conf() > 0.9f);
        REQUIRE(scanned.get_inpitch() == Catch::Approx(live.get_inpitch()).margin(0.001f));
        for (int ms = 0; ms < 500; ++ms)
        {
            const auto a = scanned.get_manual_tune().get_inpitch(ms / 1000.0f);
            const auto b = live.get_manual_tune().get_inpitch(ms / 1000.0f);
            REQUIRE(a.pitch == Catch::Approx(b.pitch).margin(0.001f));
            REQUIRE(a.conf == Catch::Approx(b.conf).margin(0.001f));
        }
    }
}

TEST_CASE("Offline scan respects tracking and rejects invalid input", "[plugin][engine][scan]")
{
    mx_tune engine(48000);
    std::vector<float> input(24000);
    for (int i = 0; i < static_cast<int>(input.size()); ++i)
        input[i] = 0.4f * std::sin(2 * pi * 440 * i / 48000);
    engine.scan(nullptr, 100, 0.0f);
    engine.scan(input.data(), -1, 0.0f);
    engine.scan(input.data(), 100, std::numeric_limits<float>::quiet_NaN());
    engine.scan(input.data(), static_cast<int>(input.size()), 0.0f);
    REQUIRE(engine.get_conf() > 0.9f);
    REQUIRE(engine.get_manual_tune().get_inpitch(0.2f).conf == 0.0f);

    mx_tune sanitized(48000);
    sanitized.enable_track(true);
    input[100] = std::numeric_limits<float>::infinity();
    input[200] = std::numeric_limits<float>::quiet_NaN();
    sanitized.scan(input.data(), static_cast<int>(input.size()), 0.0f);
    REQUIRE(std::isfinite(sanitized.get_inpitch()));
    REQUIRE(sanitized.get_conf() > 0.9f);
    REQUIRE(sanitized.get_manual_tune().get_inpitch(0.2f).conf > 0.9f);
}

TEST_CASE("Pitch motion parameters persist and old states reset them", "[plugin][state][pitch-motion]")
{
    MXTuneAudioProcessor original, restored;
    original.set_parameter(MXTuneAudioProcessor::PARAMETER_ID_DRIFT_CORRECTION, 0.7f);
    original.set_parameter(MXTuneAudioProcessor::PARAMETER_ID_VIBRATO_PRESERVATION, 0.4f);
    juce::MemoryBlock state;
    original.getStateInformation(state);
    restored.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    REQUIRE(restored.get_parameter(MXTuneAudioProcessor::PARAMETER_ID_DRIFT_CORRECTION) == Catch::Approx(0.7f));
    REQUIRE(restored.get_parameter(MXTuneAudioProcessor::PARAMETER_ID_VIBRATO_PRESERVATION) == Catch::Approx(0.4f));
    const juce::File fixture(juce::String(MXTUNE_TEST_FIXTURE_DIR) + "/state-v2.0.1.b64");
    juce::MemoryBlock old;
    REQUIRE(old.fromBase64Encoding(fixture.loadFileAsString().trim()));
    restored.setStateInformation(old.getData(), static_cast<int>(old.getSize()));
    REQUIRE(restored.get_parameter(MXTuneAudioProcessor::PARAMETER_ID_DRIFT_CORRECTION) == 0.0f);
    REQUIRE(restored.get_parameter(MXTuneAudioProcessor::PARAMETER_ID_VIBRATO_PRESERVATION) == 0.0f);
}

TEST_CASE("Offline transient markers are independent of scan block size", "[plugin][engine][scan][transient]")
{
    constexpr int rate = 48000;
    std::vector<float> audio(rate, 0.0f);
    for (int start : {rate / 10, rate / 2, 4 * rate / 5})
        for (int i = 0; i < rate / 20; ++i)
            audio[start + i] = 0.4f * std::sin(2 * pi * 440 * i / rate);
    mx_tune whole(rate), chunks(rate);
    whole.enable_track(true);
    chunks.enable_track(true);
    whole.scan(audio.data(), rate, 0.0f);
    for (int offset = 0; offset < rate; offset += 257)
        chunks.scan(audio.data() + offset, std::min(257, rate - offset), static_cast<float>(offset) / rate);
    const auto& a = whole.get_scan_transients();
    const auto& b = chunks.get_scan_transients();
    REQUIRE(a.size() == 3);
    REQUIRE(b.size() == a.size());
    for (std::size_t i = 0; i < a.size(); ++i)
        REQUIRE(b[i] == Catch::Approx(a[i]).margin(0.00001));
    chunks.clear_pitch();
    REQUIRE(chunks.get_scan_transients().empty());
}

TEST_CASE("Audio file analysis imports a whole clip at the playhead", "[plugin][analysis][file]")
{
    const auto file = juce::File::createTempFile(".wav");
    struct DeleteFile { juce::File file; ~DeleteFile() { file.deleteFile(); } } cleanup{file};
    {
        juce::FileOutputStream out(file);
        REQUIRE(out.openedOk());
        constexpr int rate = 48000, samples = rate;
        out.write("RIFF", 4); out.writeInt(36 + samples * 4); out.write("WAVEfmt ", 8);
        out.writeInt(16); out.writeShort(1); out.writeShort(2);
        out.writeInt(rate); out.writeInt(rate * 4); out.writeShort(4); out.writeShort(16);
        out.write("data", 4); out.writeInt(samples * 4);
        for (int i = 0; i < samples; ++i)
        {
            out.writeShort(0);
            const float sample = i >= rate / 10 && i < 9 * rate / 10
                ? 0.4f * std::sin(2 * pi * 220 * i / rate) : 0.0f;
            out.writeShort(static_cast<short>(sample * 32767));
        }
    }
    std::atomic<bool> cancelled {false};
    std::string error;
    const auto analysis = analyze_audio_file(file, cancelled, error);
    REQUIRE(error.empty());
    REQUIRE(analysis.duration == Catch::Approx(1.0f));
    REQUIRE_FALSE(analysis.contour.empty());
    REQUIRE_FALSE(analysis.transients.empty());
    MXTuneAudioProcessor processor;
    processor.set_parameter(MXTuneAudioProcessor::PARAMETER_ID_ENABLE_TRACK, 1.0f);
    REQUIRE(processor.apply_clip_analysis(analysis, 2.0f));
    REQUIRE(processor.get_parameter(MXTuneAudioProcessor::PARAMETER_ID_ENABLE_TRACK) == 0.0f);
    REQUIRE(processor.get_manual_tune().get_inpitch(2.5f).pitch == Catch::Approx(-12.0f).margin(0.2f));
    REQUIRE_FALSE(processor.get_mt_tune()->get_scan_transients().empty());
    juce::MemoryBlock state;
    processor.getStateInformation(state);
    MXTuneAudioProcessor restored;
    restored.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    REQUIRE(restored.get_manual_tune().get_inpitch(2.5f).pitch == Catch::Approx(-12.0f).margin(0.2f));
    REQUIRE(restored.get_mt_tune()->get_scan_transients() == processor.get_mt_tune()->get_scan_transients());
    REQUIRE_FALSE(restored.apply_clip_analysis(analysis, 599.5f));
    REQUIRE_FALSE(restored.apply_clip_analysis(analysis, -1.0f));
    cancelled.store(true);
    REQUIRE(analyze_audio_file(file, cancelled, error).contour.empty());
    REQUIRE(analyze_audio_file(file.getSiblingFile("missing-mxtune-file.wav"), cancelled, error).contour.empty());
    REQUIRE_FALSE(error.empty());
}

TEST_CASE("Invalid imported contours leave existing pitch untouched", "[plugin][analysis][validation]")
{
    MXTuneAudioProcessor processor;
    processor.get_manual_tune().set_inpitch(1.0f, 2.0f, {3.0f, 0.95f});
    clip_analysis invalid;
    invalid.duration = 1.0f;
    invalid.contour = {{0.0f, 0.0f, 0.95f}, {0.5f, 2.0f, 0.9f}, {0.4f, 1.0f, 0.9f}};
    REQUIRE_FALSE(processor.apply_clip_analysis(invalid, 1.0f));
    REQUIRE(processor.get_manual_tune().get_inpitch(1.5f).pitch == 3.0f);
    invalid.contour = {{0.0f, std::numeric_limits<float>::quiet_NaN(), 1.0f}};
    REQUIRE_FALSE(processor.apply_clip_analysis(invalid, 1.0f));
}

TEST_CASE("Source analysis slices preserve boundary pitch and relative transients", "[plugin][analysis][ara]")
{
    clip_analysis source;
    source.duration = 4.0f;
    source.contour = {{0.0f, 1.0f, 0.9f}, {1.0f, 2.0f, 0.8f},
                      {2.0f, 3.0f, 0.7f}, {3.0f, 4.0f, 0.6f}};
    source.transients = {0.5, 1.5, 2.5, 3.0};
    clip_analysis slice;
    REQUIRE(slice_clip_analysis(source, 1.5, 3.0, slice));
    REQUIRE(slice.duration == Catch::Approx(1.5f));
    REQUIRE(slice.contour.size() == 2);
    REQUIRE(slice.contour[0].time == 0.0f);
    REQUIRE(slice.contour[0].pitch == 2.0f);
    REQUIRE(slice.contour[1].time == 0.5f);
    REQUIRE(slice.contour[1].pitch == 3.0f);
    REQUIRE(slice.transients == std::vector<double>{0.0, 1.0});
    REQUIRE_FALSE(slice_clip_analysis(source, -1.0, 1.0, slice));
    REQUIRE_FALSE(slice_clip_analysis(source, 3.0, 5.0, slice));
    REQUIRE_FALSE(slice_clip_analysis(source, 1.0, 1.0, slice));
    REQUIRE_FALSE(slice_clip_analysis(source, 0.0, std::numeric_limits<double>::quiet_NaN(), slice));
    REQUIRE_FALSE(slice_clip_analysis(source, 0.0, 1.0, source));
    REQUIRE(slice.duration == 1.5f);
}
