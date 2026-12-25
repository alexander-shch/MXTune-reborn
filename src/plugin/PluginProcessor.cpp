#include "PluginProcessor.h"
#include "PluginGui.h"
#include "ARAIntegration.h"
#include <list>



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
}

MXTuneAudioProcessor::~MXTuneAudioProcessor()
{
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
        _sample_rate = (std::uint32_t)sampleRate;
        _mx_tune->set_sample_rate(_sample_rate);
        _report_latency_samples();
    }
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
    auto totalNumInputChannels  = getTotalNumInputChannels();
    auto totalNumOutputChannels = getTotalNumOutputChannels();
    
    
    for (auto i = totalNumInputChannels; i < totalNumOutputChannels; ++i)
        buffer.clear (i, 0, buffer.getNumSamples());

    if (_is_bypassed)
    {
        _is_bypassed = false;
        _report_latency_samples();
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
    if (!_is_bypassed)
    {
        _is_bypassed = true;
        _report_latency_samples();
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
    root.setProperty("misc", String(_misc_param.c_str(), _misc_param.length()), nullptr);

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
            _misc_param = misc.toString().toStdString();
            _mx_tune->set_misc_param(_misc_param);
            _apply_misc_param();
            _report_latency_samples();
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
            _misc_param = root.getProperty("misc").toString().toStdString();
            _mx_tune->set_misc_param(_misc_param);
            _apply_misc_param();
            _report_latency_samples();
        }
    }
    
    _mx_tune->get_manual_tune().enable_history();
}


void MXTuneAudioProcessor::parameterValueChanged (int parameterIndex, float newValue)
{
    if (parameterIndex < 0 || parameterIndex >= PARAMETER_ID_NUM)
        return;
    std::lock_guard<std::mutex> l(_mtx);
    // DSP handlers use the original scaled units.
    newValue = _parameters[parameterIndex].parameter->fromNormalized(newValue) / _parameters[parameterIndex].scale;

    if (parameterIndex >= PARAMETER_ID_A && parameterIndex <= PARAMETER_ID_Ab)
    {
        _notes[parameterIndex - PARAMETER_ID_A] = (newValue > 0)? 1: -1;
        if (_mx_tune)
        {
            _mx_tune->set_at_note(_notes);
        }
    }
    else if (parameterIndex == PARAMETER_ID_AT_AMOUNT)
    {
        _at_amount = newValue;
        if (_mx_tune)
        {
            _mx_tune->set_at_amount(newValue);
        }
    }
    else if (parameterIndex == PARAMETER_ID_AT_SMOOTH)
    {
        _at_smooth = newValue;
        if (_mx_tune)
        {
            _mx_tune->set_at_smooth(newValue);
        }
    }
    else if (parameterIndex == PARAMETER_ID_ENABLE_AUTOTUNE)
    {
        _is_enable_at = newValue > 0.;
        if (_mx_tune)
        {
            _mx_tune->enable_auto_tune(_is_enable_at);
        }
    }
    else if (parameterIndex == PARAMETER_ID_ENABLE_TRACK)
    {
        _is_enable_track = newValue > 0.;
        if (_mx_tune)
        {
            _mx_tune->enable_track(_is_enable_track);
        }
    }
    else if (parameterIndex == PARAMETER_ID_DET_ALG)
    {
        _det_alg = round(newValue * _parameters[parameterIndex].scale);
        if (_mx_tune)
        {
            _mx_tune->set_detector(_det_alg);
        }
    }
    else if (parameterIndex == PARAMETER_ID_SFT_ALG)
    {
        _sft_alg = round(newValue * _parameters[parameterIndex].scale);
        if (_mx_tune)
        {
            _mx_tune->set_shifter(_sft_alg);
            _report_latency_samples();
        }
    }
    else if (parameterIndex == PARAMETER_ID_VTHRESH)
    {
        _conf_thresh = newValue * _parameters[parameterIndex].scale;
        if (_mx_tune)
        {
            _mx_tune->set_conf_shift_thresh(_conf_thresh);
            _mx_tune->set_conf_detect_thresh((_conf_thresh > 0.2)? (_conf_thresh - 0.2): 0.1);
        }
    }
    else if (parameterIndex == PARAMETER_ID_AFREQ)
    {
        _afreq = newValue * _parameters[parameterIndex].scale;
        if (_mx_tune)
        {
            _mx_tune->set_aref(_afreq);
        }
    }
    else if (parameterIndex == PARAMETER_ID_DET_GATE)
    {
        _det_gate = newValue * _parameters[parameterIndex].scale;
        if (_mx_tune)
        {
            _mx_tune->set_detect_gate(-_det_gate);
        }
    }
    else if (parameterIndex == PARAMETER_ID_DET_MIN_FREQ)
    {
        _det_min_freq = newValue * _parameters[parameterIndex].scale;
        if (_mx_tune)
        {
            _mx_tune->set_detect_freq_range(_det_min_freq, _det_max_freq);
        }
    }
    else if (parameterIndex == PARAMETER_ID_DRIFT_CORRECTION)
    {
        if (_mx_tune) _mx_tune->set_drift_correction(newValue);
    }
    else if (parameterIndex == PARAMETER_ID_VIBRATO_PRESERVATION)
    {
        if (_mx_tune) _mx_tune->set_vibrato_preservation(newValue);
    }
    else if (parameterIndex == PARAMETER_ID_DET_MAX_FREQ)
    {
        _det_max_freq = newValue * _parameters[parameterIndex].scale;
        if (_mx_tune)
        {
            _mx_tune->set_detect_freq_range(_det_min_freq, _det_max_freq);
        }
    }
    
    if (!_gesture_is_starting)
    {
        _parameter_update_id++;
    }
    
}

void MXTuneAudioProcessor::parameterGestureChanged (int parameterIndex, bool gestureIsStarting)
{
    _gesture_is_starting = gestureIsStarting;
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
    _misc_param = misc_param;
    if (_mx_tune)
    {
        _mx_tune->set_misc_param(_misc_param);
        _apply_misc_param();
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
        setLatencySamples(_mx_tune->get_latency());
    }
}


void MXTuneAudioProcessor::_report_latency_samples()
{
    if (_is_bypassed)
    {
        setLatencySamples(0);
    }
    else
    {
        setLatencySamples(_mx_tune->get_latency());
    }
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

void MXTuneAudioProcessor::_apply_misc_param()
{
    _midi_record = _misc_param.find("midi.record=1") != _misc_param.npos;
    _midi_export = _misc_param.find("midi.export=1") != _misc_param.npos;
}
    
//==============================================================================
AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MXTuneAudioProcessor();
}
