#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include "PluginProcessor.h"
#include <algorithm>
#include <cmath>
#include <limits>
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
    REQUIRE(first.getLatencySamples() == 0);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < 64; ++i)
            REQUIRE(bypass.getSample(c, i) == expected.getSample(c, i));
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
        "snap max interval", "afreq", "detector gate", "detector min freq", "detector max freq"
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
