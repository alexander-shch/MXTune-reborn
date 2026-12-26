#include "PluginProcessor.h"
#include "PluginGui.h"
#include "ARAIntegration.h"
#include <list>
#include <cstdlib>
#include <algorithm>



//==============================================================================
MXTuneAudioProcessor::MXTuneAudioProcessor()
#ifndef JucePlugin_PreferredChannelConfigurations
    : AudioProcessor (BusesProperties()
                     #if ! JucePlugin_IsMidiEffect
                      #if ! JucePlugin_IsSynth
                       .withInput  ("Input",  AudioChannelSet::stereo(), true)
                      #endif
                       .withOutput ("Output", AudioChannelSet::stereo(), true)
                     #endif
                       )
#endif
{
    for (std::uint32_t i = 0; i < PARAMETER_ID_NUM; i++)
    {
        _parameters[i].parameter = new PluginParameter(_parameters[i].name, _parameters[i].def,
            _parameters[i].min, _parameters[i].max, _parameters[i].is_boolean);
        _parameters[i].parameter->addListener(this);
        addParameter(_parameters[i].parameter);
    }

    for (int i = 0; i < 12; ++i)
        _notes[i] = get_parameter(PARAMETER_ID_A + i) > 0 ? 1 : -1;
    
    _at_amount = get_parameter(PARAMETER_ID_AT_AMOUNT);
    _at_smooth = get_parameter(PARAMETER_ID_AT_SMOOTH);
    _is_enable_at = get_parameter(PARAMETER_ID_ENABLE_AUTOTUNE);
    _is_enable_track = get_parameter(PARAMETER_ID_ENABLE_TRACK);
    _det_alg = get_parameter(PARAMETER_ID_DET_ALG);
    _sft_alg = get_parameter(PARAMETER_ID_SFT_ALG);
    
    _conf_thresh = get_parameter(PARAMETER_ID_VTHRESH);
    
    _misc_param = "st.sequence_ms=16\n"
                    "st.seekwindow_ms=4\n"
                    "st.overlap_ms=4\n"
                    "midi.record=0\n"
                    "midi.export=0\n";
                    
    _create_mxtune(_sample_rate);
    // Host latency notifications may take locks. Deliver them on the message
    // thread rather than from automation or the audio callback.
    if (juce::MessageManager::getInstanceWithoutCreating() != nullptr)
        startTimerHz(20);
}

MXTuneAudioProcessor::~MXTuneAudioProcessor()
{
    stopTimer();
    delete _pending_misc.exchange(nullptr);
    _reclaim_retired_misc();
    for (std::uint32_t i = 0; i < PARAMETER_ID_NUM; i++)
        _parameters[i].parameter->removeListener(this);
}

//==============================================================================
const String MXTuneAudioProcessor::getName() const
{
    return JucePlugin_Name;
}

bool MXTuneAudioProcessor::acceptsMidi() const
{
   #if JucePlugin_WantsMidiInput
    return true;
   #else
    return false;
   #endif
}

bool MXTuneAudioProcessor::producesMidi() const
{
   #if JucePlugin_ProducesMidiOutput
    return true;
   #else
    return false;
   #endif
}

bool MXTuneAudioProcessor::isMidiEffect() const
{
   #if JucePlugin_IsMidiEffect
    return true;
   #else
    return false;
   #endif
}

double MXTuneAudioProcessor::getTailLengthSeconds() const
{
    return 0.0;
}

int MXTuneAudioProcessor::getNumPrograms()
{
    return 1;   // NB: some hosts don't cope very well if you tell them there are 0 programs,
                // so this should be at least 1, even if you're not really implementing programs.
}

int MXTuneAudioProcessor::getCurrentProgram()
{
    return 0;
}

void MXTuneAudioProcessor::setCurrentProgram (int index)
{
}

const String MXTuneAudioProcessor::getProgramName (int index)
{
    return {};
}

void MXTuneAudioProcessor::changeProgramName (int index, const String& newName)
{
}

//==============================================================================
void MXTuneAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    if (_mx_tune && _sample_rate != (std::uint32_t)sampleRate)
    {
        delete _pending_misc.exchange(nullptr);
        _reclaim_retired_misc();
        _sample_rate = (std::uint32_t)sampleRate;
        _mx_tune->set_misc_param(get_misc_param());
        _mx_tune->set_sample_rate(_sample_rate);
        {
            const std::lock_guard<std::mutex> lock(_misc_mutex);
            _mx_tune->set_output_delay(_requested_delay);
        }
        _request_latency_samples();
    }
    _apply_pending_misc();
    _apply_pending_parameters();
    _report_latency_samples();
#if JucePlugin_Enable_ARA
    prepareToPlayForARA(sampleRate, samplesPerBlock, getMainBusNumOutputChannels(), getProcessingPrecision());
#endif
}

void MXTuneAudioProcessor::releaseResources()
{
#if JucePlugin_Enable_ARA
    releaseResourcesForARA();
#endif
}

#ifndef JucePlugin_PreferredChannelConfigurations
bool MXTuneAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
  #if JucePlugin_IsMidiEffect
    ignoreUnused (layouts);
    return true;
  #else
    // This is the place where you check if the layout is supported.
    // In this template code we only support mono or stereo.
    if (layouts.getMainOutputChannelSet() != AudioChannelSet::mono()
     && layouts.getMainOutputChannelSet() != AudioChannelSet::stereo())
        return false;

    // This checks if the input layout matches the output layout
   #if ! JucePlugin_IsSynth
    if (layouts.getMainOutputChannelSet() != layouts.getMainInputChannelSet())
        return false;
   #endif

    return true;
  #endif
}
#endif

void MXTuneAudioProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midiMessages)
{
    ScopedNoDenormals noDenormals;
    _apply_pending_misc();
    _apply_pending_parameters();
    auto totalNumInputChannels  = getTotalNumInputChannels();
    auto totalNumOutputChannels = getTotalNumOutputChannels();
    
    
    for (auto i = totalNumInputChannels; i < totalNumOutputChannels; ++i)
        buffer.clear (i, 0, buffer.getNumSamples());

    if (_is_bypassed.exchange(false, std::memory_order_relaxed))
    {
        _request_latency_samples();
    }

#if JucePlugin_Enable_ARA
    if (isBoundToARA())
    {
        processBlockForARA(buffer, isRealtime(), getPlayHead());
        totalNumInputChannels = totalNumOutputChannels;
    }
#endif

    if (totalNumInputChannels > 0)
    {
        if (auto* play_head = getPlayHead())
        {
            if (auto pos = play_head->getPosition())
            {
                if (auto t   = pos->getTimeInSeconds())  _cur_time             = *t;
                if (auto b   = pos->getBpm())            _bpm                  = *b;
                if (auto ppq = pos->getPpqPosition())    _ppq_position         = *ppq;
                if (auto ts  = pos->getTimeSignature())  _time_sig_denominator = ts->denominator;
                _is_playing = pos->getIsPlaying();
            }
        }

        auto* channel_data = buffer.getWritePointer (0);
        std::int32_t num_samples =  buffer.getNumSamples();
        if (_mx_tune)
        {
            if (totalNumInputChannels > 1)
            {
                auto* right = buffer.getWritePointer(1);
                _mx_tune->run_stereo(channel_data, channel_data, right, right, num_samples, _cur_time);
            }
            else
                _mx_tune->run(channel_data, channel_data, num_samples, _cur_time);
            _record_midi_to_note(midiMessages, num_samples, _cur_time);
            _output_midi_from_note(midiMessages, num_samples, _cur_time);
        }
        
    }
    
}


void MXTuneAudioProcessor::processBlockBypassed (AudioBuffer<float>& buffer, MidiBuffer& midiMessages)
{
    _apply_pending_misc();
    _apply_pending_parameters();
    if (!_is_bypassed.exchange(true, std::memory_order_relaxed))
    {
        _request_latency_samples();
    }
#if JucePlugin_Enable_ARA
    if (isBoundToARA())
    {
        processBlockForARA(buffer, isRealtime(), getPlayHead());
        return;
    }
#endif
    AudioProcessor::processBlockBypassed(buffer, midiMessages);
}

//==============================================================================
bool MXTuneAudioProcessor::hasEditor() const
{
    return true;
}

AudioProcessorEditor* MXTuneAudioProcessor::createEditor()
{
    return new PluginGui (*this);
}

//==============================================================================
#if JucePlugin_Enable_ARA
bool MXTuneAudioProcessor::import_ara_selection()
{
    clip_analysis analysis;
    float start = 0.0f;
    return get_ara_selection_analysis(getEditorView(), analysis, start) && apply_clip_analysis(analysis, start);
}
#endif

bool MXTuneAudioProcessor::apply_clip_analysis(const clip_analysis& analysis, float start)
{
    if (!_mx_tune || !std::isfinite(start) || start < 0.0f
        || !std::isfinite(analysis.duration) || analysis.duration <= 0.0f
        || start + analysis.duration >= 599.999f || analysis.contour.empty())
        return false;
    float previous = -1.0f;
    for (const auto& frame : analysis.contour)
    {
        if (!std::isfinite(frame.time) || !std::isfinite(frame.pitch) || !std::isfinite(frame.confidence)
            || frame.time < 0 || frame.time <= previous || frame.time >= analysis.duration
            || frame.pitch < -48 || frame.pitch > 39 || frame.confidence < 0 || frame.confidence > 1)
            return false;
        previous = frame.time;
    }

    const bool wasSuspended = isSuspended();
    suspendProcessing(true);
    auto& manual = _mx_tune->get_manual_tune();
    manual.set_inpitch(start, start + analysis.duration, {});
    for (std::size_t i = 0; i < analysis.contour.size(); ++i)
    {
        const auto& frame = analysis.contour[i];
        const float end = i + 1 < analysis.contour.size() ? analysis.contour[i + 1].time : analysis.duration;
        manual.set_inpitch(start + frame.time, start + end, {frame.pitch, frame.confidence});
    }
    std::vector<double> transients;
    for (double t : _mx_tune->get_scan_transients())
        if (t < start || t >= start + analysis.duration) transients.push_back(t);
    for (double t : analysis.transients)
        if (std::isfinite(t) && t >= 0 && t < analysis.duration) transients.push_back(start + t);
    _mx_tune->set_scan_transients(transients);
    set_parameter(PARAMETER_ID_ENABLE_TRACK, 0.0f);
    suspendProcessing(wasSuspended);
    return true;
}

void MXTuneAudioProcessor::snap_key(float minLength, float maxInterval, float attack, float release, float amount)
{
    // The editor can snap while transport is stopped, before a block consumes
    // pending automation. Use the current host scale for this editor action.
    std::int32_t notes[12];
    for (int i = 0; i < 12; ++i)
        notes[i] = get_parameter(PARAMETER_ID_A + i) > 0.0f ? 1 : -1;
    const auto& transients = _mx_tune->get_scan_transients();
    _mx_tune->get_manual_tune().snap_key(notes, minLength, maxInterval, attack, release, amount,
                                       transients.empty() ? nullptr : &transients);
}

void MXTuneAudioProcessor::getStateInformation (MemoryBlock& destData)
{
    if (_mx_tune == nullptr)
        return;

    float time_begin = 0;
    float time_end = _mx_tune->get_manual_tune().get_time_len();

    ValueTree root("MXTuneState");

    // inpitch: one child element per pitch node
    {
        ValueTree inpitchTree("inpitch");
        std::list<std::pair<manual_tune::pitch_node, float>> inpitch =
            _mx_tune->get_manual_tune().get_inpitch(time_begin, time_end);
        for (auto& i : inpitch)
        {
            ValueTree node("p");
            node.setProperty("pitch", i.first.pitch, nullptr);
            node.setProperty("conf",  i.first.conf,  nullptr);
            node.setProperty("time",  i.second,       nullptr);
            inpitchTree.appendChild(node, nullptr);
        }
        // A final boundary closes the last run when the state is restored.
        if (!inpitch.empty())
        {
            ValueTree end("p");
            end.setProperty("pitch", inpitch.back().first.pitch, nullptr);
            end.setProperty("conf", inpitch.back().first.conf, nullptr);
            end.setProperty("time", time_end, nullptr);
            inpitchTree.appendChild(end, nullptr);
        }
        root.appendChild(inpitchTree, nullptr);
    }

    // tune nodes
    {
        ValueTree tuneTree("tune");
        std::list<std::shared_ptr<manual_tune::tune_node>> tune =
            _mx_tune->get_manual_tune().get_tune(time_begin, time_end);
        for (auto& i : tune)
        {
            ValueTree node("n");
            node.setProperty("is_manual",   (int)i->is_manual,   nullptr);
            node.setProperty("time_start",  i->time_start,        nullptr);
            node.setProperty("time_end",    i->time_end,          nullptr);
            node.setProperty("pitch_start", i->pitch_start,       nullptr);
            node.setProperty("pitch_end",   i->pitch_end,         nullptr);
            node.setProperty("attack",      i->attack,            nullptr);
            node.setProperty("release",     i->release,           nullptr);
            node.setProperty("amount",      i->amount,            nullptr);
            tuneTree.appendChild(node, nullptr);
        }
        root.appendChild(tuneTree, nullptr);
    }

    ValueTree transientsTree("transients");
    for (double time : _mx_tune->get_scan_transients())
    {
        ValueTree point("t");
        point.setProperty("time", time, nullptr);
        transientsTree.appendChild(point, nullptr);
    }
    root.appendChild(transientsTree, nullptr);

    // parameters — one child element per parameter, preserving order
    {
        ValueTree paramsTree("params");
        for (std::uint32_t i = 0; i < PARAMETER_ID_NUM; i++)
        {
            ValueTree p("p");
            p.setProperty("v", get_parameter(i), nullptr);
            paramsTree.appendChild(p, nullptr);
        }
        root.appendChild(paramsTree, nullptr);
    }

    // misc_param
    const auto misc = get_misc_param();
    root.setProperty("misc", String(misc.c_str(), misc.length()), nullptr);

    MemoryOutputStream stream(destData, false);
    root.writeToStream(stream);
}

void MXTuneAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (sizeInBytes < 1 || _mx_tune == nullptr)
    {
        return;
    }

    const char *first = static_cast<const char *>(data);
    const char *last = first + sizeInBytes - 1;


    auto& manual = _mx_tune->get_manual_tune();
    struct RestoreHistory
    {
        manual_tune& tune;
        ~RestoreHistory() { tune.enable_history(); }
    } restoreHistory{manual};
    manual.disable_history();

    if (*first == '{' && *last == '}')
    {
        var root = JSON::fromString(String(first, sizeInBytes));
        if (root.isVoid())
        {
            return;
        }
        
        if (!root.hasProperty("inpitch")
            /*|| !root.hasProperty("outpitch")*/
            || !root.hasProperty("tune"))
        {
            return;
        }
        
        if (!root["inpitch"].isArray() || !root["tune"].isArray())
            return;
        set_parameter(PARAMETER_ID_DRIFT_CORRECTION, 0.0f);
        set_parameter(PARAMETER_ID_VIBRATO_PRESERVATION, 0.0f);
        _mx_tune->set_scan_transients({});
        manual.reset_state();

        {
            var inpitch = root["inpitch"];
            if (!inpitch.isArray())
            {
                return;
            }
            
            std::int32_t size = inpitch.size();
            if (size > 0
                && inpitch[0].hasProperty("pitch")
                && inpitch[0].hasProperty("conf")
                && inpitch[0].hasProperty("time"))
            {
                manual_tune::pitch_node last_pitch;
                last_pitch.pitch = inpitch[0]["pitch"];
                last_pitch.conf = inpitch[0]["conf"];
                float last_time = inpitch[0]["time"];
                for (std::int32_t i = 1; i < size; i++)
                {
                    if (inpitch[i].hasProperty("pitch")
                        && inpitch[i].hasProperty("conf")
                        && inpitch[i].hasProperty("time"))
                    {
                        manual_tune::pitch_node pitch;
                        pitch.pitch = inpitch[i]["pitch"];
                        pitch.conf = inpitch[i]["conf"];
                        float time = inpitch[i]["time"];
                        
                        _mx_tune->get_manual_tune().set_inpitch(last_time, time, last_pitch);
                        last_pitch = pitch;
                        last_time = time;
                    }
                }
            }
        }
        
        {
            var tune = root["tune"];
            if (!tune.isArray())
            {
                return;
            }
            
            std::int32_t size = tune.size();
            for (std::int32_t i = 0; i < size; i++)
            {
                std::shared_ptr<manual_tune::tune_node> node(new manual_tune::tune_node);
                
                if (tune[i].hasProperty("is_manual"))
                {
                    node->is_manual = tune[i]["is_manual"];
                }
                
                if (tune[i].hasProperty("time_start")
                    && tune[i].hasProperty("time_end")
                    && tune[i].hasProperty("pitch_start")
                    && tune[i].hasProperty("pitch_end")
                    && tune[i].hasProperty("attack")
                    && tune[i].hasProperty("release")
                    && tune[i].hasProperty("amount"))
                {
                    node->time_start = tune[i]["time_start"];
                    node->time_end = tune[i]["time_end"];
                    node->pitch_start = tune[i]["pitch_start"];
                    node->pitch_end = tune[i]["pitch_end"];
                    node->attack = tune[i]["attack"];
                    node->release = tune[i]["release"];
                    node->amount = tune[i]["amount"];
                    
                    _mx_tune->get_manual_tune().add_tune(node);
                }
            }
        }
        
        if (root.hasProperty("parameters") || root.hasProperty("paramters"))
        {
            var paramters = root.hasProperty("parameters") ? root["parameters"] : root["paramters"];
            if (!paramters.isArray())
            {
                return;
            }
            
            std::int32_t size = paramters.size();
            for (std::int32_t i = 0; i < size && i < PARAMETER_ID_NUM; i++)
            {
                set_parameter(i, paramters[i]);
            }
        }

        if (root.hasProperty("misc"))
        {
            var misc = root["misc"];
            if (!misc.isString())
            {
                return;
            }
            set_misc_param(misc.toString().toStdString());
        }
    }
    else
    {
        // New ValueTree binary format
        MemoryInputStream stream(data, (size_t)sizeInBytes, false);
        ValueTree root = ValueTree::readFromStream(stream);

        if (!root.isValid() || root.getType() != Identifier("MXTuneState"))
        {
            _mx_tune->get_manual_tune().enable_history();
            return;
        }

        ValueTree inpitchTree = root.getChildWithName("inpitch");
        ValueTree tuneTree    = root.getChildWithName("tune");

        if (!inpitchTree.isValid() || !tuneTree.isValid())
        {
            _mx_tune->get_manual_tune().enable_history();
            return;
        }

        set_parameter(PARAMETER_ID_DRIFT_CORRECTION, 0.0f);
        set_parameter(PARAMETER_ID_VIBRATO_PRESERVATION, 0.0f);
        _mx_tune->set_scan_transients({});
        manual.reset_state();

        // inpitch: set_inpitch expects consecutive (last, current) pairs
        {
            int numNodes = inpitchTree.getNumChildren();
            if (numNodes > 0)
            {
                ValueTree firstNode = inpitchTree.getChild(0);
                manual_tune::pitch_node last_pitch;
                last_pitch.pitch = (float)(double)firstNode.getProperty("pitch", 0.0);
                last_pitch.conf  = (float)(double)firstNode.getProperty("conf",  0.0);
                float last_time  = (float)(double)firstNode.getProperty("time",  0.0);

                for (int i = 1; i < numNodes; i++)
                {
                    ValueTree node = inpitchTree.getChild(i);
                    manual_tune::pitch_node pitch;
                    pitch.pitch = (float)(double)node.getProperty("pitch", 0.0);
                    pitch.conf  = (float)(double)node.getProperty("conf",  0.0);
                    float time  = (float)(double)node.getProperty("time",  0.0);

                    _mx_tune->get_manual_tune().set_inpitch(last_time, time, last_pitch);
                    last_pitch = pitch;
                    last_time  = time;
                }
            }
        }

        // tune nodes
        for (int i = 0; i < tuneTree.getNumChildren(); i++)
        {
            ValueTree node = tuneTree.getChild(i);
            auto tuneNode = std::make_shared<manual_tune::tune_node>();
            tuneNode->is_manual   = (int)node.getProperty("is_manual",   0);
            tuneNode->time_start  = (float)(double)node.getProperty("time_start",  0.0);
            tuneNode->time_end    = (float)(double)node.getProperty("time_end",    0.0);
            tuneNode->pitch_start = (float)(double)node.getProperty("pitch_start", 0.0);
            tuneNode->pitch_end   = (float)(double)node.getProperty("pitch_end",   0.0);
            tuneNode->attack      = (float)(double)node.getProperty("attack",      0.0);
            tuneNode->release     = (float)(double)node.getProperty("release",     0.0);
            tuneNode->amount      = (float)(double)node.getProperty("amount",      0.0);
            _mx_tune->get_manual_tune().add_tune(tuneNode);
        }

        const ValueTree transientsTree = root.getChildWithName("transients");
        std::vector<double> transients;
        for (int i = 0; i < transientsTree.getNumChildren(); ++i)
            transients.push_back(static_cast<double>(transientsTree.getChild(i).getProperty("time", -1.0)));
        _mx_tune->set_scan_transients(transients);

        // parameters
        ValueTree paramsTree = root.getChildWithName("params");
        if (paramsTree.isValid())
        {
            int numParams = paramsTree.getNumChildren();
            for (int i = 0; i < numParams && i < PARAMETER_ID_NUM; i++)
                set_parameter(i, (float)(double)paramsTree.getChild(i).getProperty("v", 0.0));
        }

        // misc_param
        if (root.hasProperty("misc"))
        {
            set_misc_param(root.getProperty("misc").toString().toStdString());
        }
    }
    
    _mx_tune->get_manual_tune().enable_history();
}


void MXTuneAudioProcessor::parameterValueChanged(int index, float)
{
    if (index < 0 || index >= PARAMETER_ID_NUM) return;
    // The parameter itself stores the latest normalized value atomically.
    // Publish only a bit here, even when called from the host audio thread.
    _pending_parameters.publish(static_cast<unsigned>(index));
    _parameter_update_id.fetch_add(1, std::memory_order_relaxed);
}

void MXTuneAudioProcessor::parameterGestureChanged(int, bool)
{
}

void MXTuneAudioProcessor::_apply_pending_parameters()
{
    const auto pending = _pending_parameters.take();
    if (!pending || !_mx_tune) return;
    auto changed = [pending](int id) { return (pending & (std::uint64_t{1} << id)) != 0; };

    bool notesChanged = false;
    for (int i = 0; i < 12; ++i)
        if (changed(PARAMETER_ID_A + i)) notesChanged = true;
    if (notesChanged)
    {
        for (int i = 0; i < 12; ++i)
            _notes[i] = get_parameter(PARAMETER_ID_A + i) > 0.0f ? 1 : -1;
        _mx_tune->set_at_note(_notes);
    }
    if (changed(PARAMETER_ID_AT_AMOUNT))
        _mx_tune->set_at_amount(_at_amount = get_parameter(PARAMETER_ID_AT_AMOUNT));
    if (changed(PARAMETER_ID_AT_SMOOTH))
        _mx_tune->set_at_smooth(_at_smooth = get_parameter(PARAMETER_ID_AT_SMOOTH));
    if (changed(PARAMETER_ID_ENABLE_AUTOTUNE))
        _mx_tune->enable_auto_tune(_is_enable_at = get_parameter(PARAMETER_ID_ENABLE_AUTOTUNE) > 0.0f);
    if (changed(PARAMETER_ID_ENABLE_TRACK))
        _mx_tune->enable_track(_is_enable_track = get_parameter(PARAMETER_ID_ENABLE_TRACK) > 0.0f);
    if (changed(PARAMETER_ID_DET_ALG))
    {
        _det_alg = static_cast<std::uint32_t>(std::lround(get_parameter(PARAMETER_ID_DET_ALG)));
        _mx_tune->set_detector(_det_alg);
    }
    if (changed(PARAMETER_ID_SFT_ALG))
    {
        _sft_alg = static_cast<std::uint32_t>(std::lround(get_parameter(PARAMETER_ID_SFT_ALG)));
        _mx_tune->set_shifter(_sft_alg);
        _request_latency_samples();
    }
    if (changed(PARAMETER_ID_VTHRESH))
    {
        _conf_thresh = get_parameter(PARAMETER_ID_VTHRESH);
        _mx_tune->set_conf_shift_thresh(_conf_thresh);
        _mx_tune->set_conf_detect_thresh(_conf_thresh > 0.2f ? _conf_thresh - 0.2f : 0.1f);
    }
    if (changed(PARAMETER_ID_AFREQ))
        _mx_tune->set_aref(_afreq = get_parameter(PARAMETER_ID_AFREQ));
    if (changed(PARAMETER_ID_DET_GATE))
        _mx_tune->set_detect_gate(-(_det_gate = get_parameter(PARAMETER_ID_DET_GATE)));
    if (changed(PARAMETER_ID_DET_MIN_FREQ) || changed(PARAMETER_ID_DET_MAX_FREQ))
    {
        _det_min_freq = get_parameter(PARAMETER_ID_DET_MIN_FREQ);
        _det_max_freq = get_parameter(PARAMETER_ID_DET_MAX_FREQ);
        _mx_tune->set_detect_freq_range(_det_min_freq, _det_max_freq);
    }
    if (changed(PARAMETER_ID_DRIFT_CORRECTION))
        _mx_tune->set_drift_correction(get_parameter(PARAMETER_ID_DRIFT_CORRECTION));
    if (changed(PARAMETER_ID_VIBRATO_PRESERVATION))
        _mx_tune->set_vibrato_preservation(get_parameter(PARAMETER_ID_VIBRATO_PRESERVATION));
}

float MXTuneAudioProcessor::get_parameter(std::uint32_t id)
{
    if (id < PARAMETER_ID_NUM)
    {
        return _parameters[id].parameter->fromNormalized(_parameters[id].parameter->getValue());
    }
    return 0.;
}

void MXTuneAudioProcessor::set_parameter(std::uint32_t id, float v)
{
    if (id < PARAMETER_ID_NUM)
    {
        if (v < _parameters[id].min)
        {
            v = _parameters[id].min;
        }
        if (v > _parameters[id].max)
        {
            v = _parameters[id].max;
        }
        v = _parameters[id].parameter->toNormalized(v);
        _parameters[id].parameter->beginChangeGesture();
        _parameters[id].parameter->setValueNotifyingHost(v);
        _parameters[id].parameter->endChangeGesture();
    }
}


void MXTuneAudioProcessor::set_misc_param(const std::string& misc_param)
{
    const std::lock_guard<std::mutex> lock(_misc_mutex);
    _misc_param = misc_param;
    _midi_record.store(_misc_param.find("midi.record=1") != std::string::npos, std::memory_order_relaxed);
    _midi_export.store(_misc_param.find("midi.export=1") != std::string::npos, std::memory_order_relaxed);
    // Build the replacement off the audio thread. Exchange transfers ownership
    // of superseded updates back to this thread for destruction.
    auto update = std::make_unique<misc_update>();
    update->shifters = mx_tune::prepare_soundtouch_pair(_sample_rate.load(), _misc_param);
    text_readline lines;
    lines.load(_misc_param.c_str(), static_cast<std::uint32_t>(_misc_param.size()));
    for (auto line = lines.read_line(); !line.empty(); line = lines.read_line())
    {
        const auto separator = line.find('=');
        if (separator != std::string::npos && line.substr(0, separator) == "delay")
        {
            const long samples = std::strtol(line.c_str() + separator + 1, nullptr, 10);
            _requested_delay = samples > 0 ? static_cast<std::uint32_t>(samples) : 0;
        }
    }
    update->delay = _requested_delay;
    _reclaim_retired_misc();
    delete _pending_misc.exchange(update.release(), std::memory_order_acq_rel);
}

void MXTuneAudioProcessor::_apply_pending_misc()
{
    if (!_mx_tune) return;
    if (auto* update = _pending_misc.exchange(nullptr, std::memory_order_acquire))
    {
        _mx_tune->replace_soundtouch_pair(update->shifters);
        _mx_tune->set_output_delay(update->delay);
        // Transfer ownership to the control thread without deleting on audio.
        auto* head = _retired_misc.load(std::memory_order_relaxed);
        do { update->next = head; }
        while (!_retired_misc.compare_exchange_weak(head, update, std::memory_order_release,
                                                   std::memory_order_relaxed));
        _request_latency_samples();
    }
}

void MXTuneAudioProcessor::_reclaim_retired_misc()
{
    auto* update = _retired_misc.exchange(nullptr, std::memory_order_acq_rel);
    while (update)
    {
        auto* next = update->next;
        delete update;
        update = next;
    }
}

void MXTuneAudioProcessor::_create_mxtune(std::uint32_t sample_rate)
{
    _mx_tune.reset(new (std::nothrow) mx_tune(sample_rate));
    if (_mx_tune)
    {
        _mx_tune->set_at_note(_notes);
        _mx_tune->set_at_amount(_at_amount);
        _mx_tune->set_at_smooth(_at_smooth);
        _mx_tune->set_drift_correction(get_parameter(PARAMETER_ID_DRIFT_CORRECTION));
        _mx_tune->set_vibrato_preservation(get_parameter(PARAMETER_ID_VIBRATO_PRESERVATION));
        _mx_tune->enable_auto_tune(_is_enable_at);
        _mx_tune->enable_track(_is_enable_track);
        _mx_tune->set_detector(_det_alg);
        _mx_tune->set_shifter(_sft_alg);
        _mx_tune->set_conf_shift_thresh(_conf_thresh);
        _mx_tune->set_conf_detect_thresh((_conf_thresh > 0.2)? (_conf_thresh - 0.2): 0.1);
        _mx_tune->set_aref(_afreq);
        _mx_tune->set_detect_gate(-_det_gate);
        _mx_tune->set_detect_freq_range(_det_min_freq, _det_max_freq);
        _mx_tune->set_misc_param(_misc_param);
        _mx_tune->prepare_realtime_algorithms();
        setLatencySamples(static_cast<int>(_mx_tune->get_latency()));
    }
}

void MXTuneAudioProcessor::_request_latency_samples()
{
    if (!_mx_tune) return;
    const int latency = static_cast<int>(_mx_tune->get_latency());
    _pending_latency.store(_is_bypassed.load(std::memory_order_relaxed) ? 0 : latency,
                           std::memory_order_release);
}

void MXTuneAudioProcessor::_report_latency_samples()
{
    _reclaim_retired_misc();
    const int latency = _pending_latency.exchange(-1, std::memory_order_acquire);
    if (latency >= 0) setLatencySamples(latency);
}

void MXTuneAudioProcessor::_record_midi_to_note(MidiBuffer& midiMessages, std::int32_t num_samples, float timestamp)
{
    if (_midi_record)
    {
        std::list<mx_tune::midi_msg_node> msg_list;
        for (const auto metadata : midiMessages)
        {
            const MidiMessage result = metadata.getMessage();
            const std::int32_t sample_position = metadata.samplePosition;
            if (result.isNoteOn())
            {
                mx_tune::midi_msg_node node;
                node.msg.note_on(1, result.getNoteNumber(), result.getVelocity());
                node.sample_position = sample_position;
                msg_list.push_back(node);
            }
            else if (result.isNoteOff())
            {
                mx_tune::midi_msg_node node;
                node.msg.note_off(1, result.getNoteNumber(), result.getVelocity());
                node.sample_position = sample_position;
                msg_list.push_back(node);
            }
        }
        
        if (!msg_list.empty())
        {
            _mx_tune->record_midi_to_note(num_samples, timestamp, msg_list,
                                            get_parameter(PARAMETER_ID_DEF_ATTACK),
                                            get_parameter(PARAMETER_ID_DEF_RELEASE),
                                            get_parameter(PARAMETER_ID_DEF_AMOUNT));
        }
    }
            
}
    
void MXTuneAudioProcessor::_output_midi_from_note(MidiBuffer& midiMessages, std::int32_t num_samples, float timestamp)
{
    if (_midi_export)
    {
        midiMessages.clear();
        
        std::list<mx_tune::midi_msg_node> msg_list = _mx_tune->output_midi_from_note(num_samples, timestamp);
        for (auto& midi_msg: msg_list)
        {
            if (midi_msg.msg.is_note_on())
            {
                MidiMessage msg = MidiMessage::noteOn(midi_msg.msg.get_channel(), midi_msg.msg.get_note(), (float)60);
                midiMessages.addEvent(msg, midi_msg.sample_position);
            }
            else if (midi_msg.msg.is_note_off())
            {
                MidiMessage msg = MidiMessage::noteOff(midi_msg.msg.get_channel(), midi_msg.msg.get_note(), (float)60);
                midiMessages.addEvent(msg, midi_msg.sample_position);
            }
        }
    }
}

//==============================================================================
AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MXTuneAudioProcessor();
}
