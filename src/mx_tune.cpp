/*
 * Copyright (C) 2021-2023 Liu An Lin <liuanlin-mx@qq.com>
 * 
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 * 
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 * 
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */


#include <cctype>
#include <cmath>
#include <cstdlib>
#include "pitch_detector_aubio.h"
#include "pitch_detector_talent.h"
#include "pitch_shifter_talent.h"
#include "pitch_shifter_st.h"
#include "pitch_shifter_rb.h"
#include "pitch_shifter_smb.h"
#include "mx_tune.h"

text_readline::text_readline()
    : _text(NULL)
    , _len(0)
    , _cur(NULL)
{
}

text_readline::~text_readline()
{
}



void text_readline::load(const char *text, std::uint32_t len)
{
    _text = text;
    _len = len;
    _cur = _text;
}


std::string text_readline::read_line()
{
    if (!_text)
        return {};
    const char* end = _text + _len;
    _cur = _skip_space(_cur, end);
    const char* start = _cur;
    while (_cur < end && *_cur != '\r' && *_cur != '\n')
        ++_cur;
    return std::string(start, _cur);
}

std::string text_readline::look_line()
{
    if (!_text)
        return {};
    const char* end = _text + _len;
    const char* start = _skip_space(_cur, end);
    const char* cur = start;
    while (cur < end && *cur != '\r' && *cur != '\n')
        ++cur;
    return std::string(start, cur);
}

const char* text_readline::_skip_space(const char* str, const char* end)
{
    while (str < end && std::isspace(static_cast<unsigned char>(*str)))
        ++str;
    return str;
}

mx_tune::mx_tune(unsigned int sample_rate)
    : _tune()
    , _m_tune()
    , _detector_type(DETECTOR_TYPE_YIN_FAST)
    , _detector(new pitch_detector_aubio(sample_rate, "yinfast"))
    , _shifter_type(SHIFTER_TYPE_SOUND_TOUCH)
    , _shifter(new pitch_shifter_st(sample_rate))
    , _shifter_right(new pitch_shifter_st(sample_rate))
    , _delay(sample_rate)
    , _delay_right(sample_rate)
    , _aref(440)
    , _misc()
    , _sample_rate(sample_rate)
    , _noverlap(4)
    , _inpitch(0)
    , _conf(0.)
    , _conf_detect_thresh(0.7)
    , _conf_shift_thresh(0.9)
    , _det_min_freq(70)
    , _det_max_freq(800)
    , _det_gate(-60)
    , _track(false)
    , _auto_tune(false)
    , _midi_note_on(false)
    , _midi_note_off(false)
    , _midi_note_on_time(0)
    , _midi_note(0)
{
    _detector->set_vthresh(_conf_detect_thresh);
    _detector->set_aref(_aref);
    _shifter->set_aref(_aref);
    _shifter_right->set_aref(_aref);
    _m_tune.set_vthresh(_conf_shift_thresh);
    
    for (std::int32_t i = 0; i < 12; i++)
    {
        _notes[i] = 1;
    }
}

mx_tune::~mx_tune()
{
}

void mx_tune::set_detector(std::uint32_t detector_type)
{
    if (detector_type > DETECTOR_TYPE_YIN || detector_type == _detector_type)
    {
        return;
    }
    if (_algorithms_prepared)
    {
        _detector = _prepared_detectors[detector_type];
        _detector_type = detector_type;
        _voiced_correction.reset();
        _pitch_motion.reset();
        _samples_since_pitch = 0;
        // Prepared detectors retain their previous analysis window. Ignore it
        // until fresh input has filled the window after a switch.
        _detector_warmup_samples = 2 * ring_buffer::get_size_from_rate(_sample_rate);
        _inpitch = 0.0f;
        _conf = 0.0f;
        _detector->set_vthresh(_conf_detect_thresh);
        _detector->set_aref(_aref);
        _detector->set_freq_range(_det_min_freq, _det_max_freq);
        _detector->set_gate(_det_gate);
        return;
    }
    _set_detector(detector_type);
}

void mx_tune::set_shifter(std::uint32_t shifter_type)
{
    if (shifter_type > SHIFTER_TYPE_SMB || shifter_type == _shifter_type)
    {
        return;
    }
    if (_algorithms_prepared)
    {
        _shifter = _prepared_shifters[shifter_type][0];
        _shifter_right = _prepared_shifters[shifter_type][1];
        _shifter->reset();
        _shifter_right->reset();
        _shifter_type = shifter_type;
        _shifter->set_aref(_aref);
        _shifter_right->set_aref(_aref);
        _shifter->set_mix(_mix);
        _shifter_right->set_mix(_mix);
        _shifter->update_shifter_variables(get_inpitch(), get_inpitch());
        _shifter_right->update_shifter_variables(get_inpitch(), get_inpitch());
        return;
    }
    _set_shifter(shifter_type);
}

void mx_tune::prepare_realtime_algorithms()
{
    if (_algorithms_prepared) return;
    const auto detector = _detector_type;
    const auto shifter = _shifter_type;
    for (std::uint32_t i = 0; i < _prepared_detectors.size(); ++i)
    {
        if (i != _detector_type) _set_detector(i);
        _prepared_detectors[i] = _detector;
    }
    for (std::uint32_t i = 0; i < _prepared_shifters.size(); ++i)
    {
        if (i != _shifter_type) _set_shifter(i);
        _prepared_shifters[i] = {_shifter, _shifter_right};
    }
    _algorithms_prepared = true;
    set_detector(detector);
    set_shifter(shifter);
}

mx_tune::shifter_pair mx_tune::prepare_soundtouch_pair(std::uint32_t sample_rate, const std::string& misc)
{
    shifter_pair pair {std::make_shared<pitch_shifter_st>(sample_rate),
                       std::make_shared<pitch_shifter_st>(sample_rate)};
    text_readline lines;
    lines.load(misc.c_str(), static_cast<std::uint32_t>(misc.size()));
    for (auto line = lines.read_line(); !line.empty(); line = lines.read_line())
    {
        const auto separator = line.find('=');
        if (separator == std::string::npos) continue;
        const auto key = line.substr(0, separator);
        const auto value = line.substr(separator + 1);
        for (auto& shifter : pair) shifter->set_misc_param(key.c_str(), value.c_str());
    }
    return pair;
}

void mx_tune::replace_soundtouch_pair(shifter_pair& replacement) noexcept
{
    if (!_algorithms_prepared) return;
    if (_shifter_type == SHIFTER_TYPE_SOUND_TOUCH)
    {
        _shifter = replacement[0];
        _shifter_right = replacement[1];
    }
    _prepared_shifters[SHIFTER_TYPE_SOUND_TOUCH].swap(replacement);
}

void mx_tune::set_sample_rate(std::uint32_t sample_rate)
{
    if (_sample_rate != sample_rate)
    {
        const bool prepare = _algorithms_prepared;
        _algorithms_prepared = false;
        _prepared_detectors = {};
        _prepared_shifters = {};
        _sample_rate = sample_rate;
        _scan_next_time = -1.0;
        _scan_transients.clear();
        _set_detector(_detector_type);
        _set_shifter(_shifter_type);
        if (prepare) prepare_realtime_algorithms();
    }
}

void mx_tune::set_aref(float aref)
{
    _aref = aref;
    _detector->set_aref(aref);
    _shifter->set_aref(aref);
    _shifter_right->set_aref(aref);
}

void mx_tune::set_mix(float mix)
{
    _mix = mix;
    _shifter->set_mix(mix);
    _shifter_right->set_mix(mix);
}

void mx_tune::set_misc_param(const std::string& misc)
{
    _misc = misc;
    _apply_misc_param();
}

void mx_tune::set_at_note(int notes[12])
{
    _tune.set_note(notes);
    
    for (std::int32_t i = 0; i < 12; i++)
    {
        _notes[i] = notes[i];
    }
}

void mx_tune::set_at_pull(float pull)
{
    _tune.set_pull(pull);
}

void mx_tune::set_at_fixed(float fixed)
{
    _tune.set_fixed(fixed);
}

void mx_tune::set_at_shift(float shift)
{
    _tune.set_shift(shift);
}

void mx_tune::set_at_smooth(float smooth)
{
    _tune.set_smooth(smooth);
}

void mx_tune::set_at_amount(float amount)
{
    _tune.set_amount(amount);
}

void mx_tune::set_at_scwarp(int scwarp)
{
    _tune.set_scwarp(scwarp);
}

void mx_tune::set_conf_shift_thresh(float thresh)
{
    _conf_shift_thresh = thresh;
    _m_tune.set_vthresh(thresh);
}

void mx_tune::set_conf_detect_thresh(float thresh)
{
    _conf_detect_thresh = thresh;
    _detector->set_vthresh(_conf_detect_thresh);
}

void mx_tune::set_detect_freq_range(float min_freq, float max_freq)
{
    _det_min_freq = min_freq;
    _det_max_freq = max_freq;
    _detector->set_freq_range(_det_min_freq, _det_max_freq);
}

void mx_tune::set_detect_gate(float db)
{
    _det_gate = db;
    _detector->set_gate(_det_gate);
}


void mx_tune::clear_note()
{
    _m_tune.clear_note();
}

void mx_tune::clear_pitch()
{
    _m_tune.clear_inpitch();
    _scan_transients.clear();
    _scan_next_time = -1.0;
    _m_tune.clear_outpitch();
}

void mx_tune::enable_history()
{
    _m_tune.enable_history();
}

void mx_tune::disable_history()
{
    _m_tune.disable_history();
}

void mx_tune::undo()
{
    _m_tune.undo();
}

void mx_tune::redo()
{
    _m_tune.redo();
}

    
void mx_tune::snap_key(float time_min_len, float time_max_interval, float attack, float release, float amount)
{
    _m_tune.snap_key(_notes, time_min_len, time_max_interval, attack, release, amount,
                     _scan_transients.empty() ? nullptr : &_scan_transients);
}

void mx_tune::snap_to_inpitch()
{
    _m_tune.snap_to_inpitch();
}


std::list<std::pair<manual_tune::pitch_node, float> > mx_tune::get_outpitch(float time_begin, float time_end)
{
    auto pitch_list = _m_tune.get_outpitch(time_begin, time_end);
    
    if (_auto_tune)
    {
        for (auto& item : pitch_list)
        {
            if (item.first.conf < _conf_shift_thresh)
            {
                manual_tune::pitch_node inpitch = _m_tune.get_inpitch(item.second);
                if (inpitch.conf >= _conf_shift_thresh)
                {
                    item.first.pitch = _tune.tune(inpitch.pitch);
                    item.first.conf = inpitch.conf;
                }
            }
        }
    }
    return pitch_list;
}


bool mx_tune::_detect_pitch(float sample, float time_end, float& pitch, float& confidence)
{
    const bool warming_up = _detector_warmup_samples > 0;
    if (warming_up) --_detector_warmup_samples;
    if (!_detector->get_pitch(std::isfinite(sample) ? sample : 0.0f, pitch, confidence))
        return false;
    if (warming_up) confidence = 0.0f;

    const bool valid = std::isfinite(pitch) && std::isfinite(confidence)
        && pitch >= -48.0f && pitch <= 39.0f;
    if (_track && valid && std::isfinite(time_end) && time_end >= 0.0f)
    {
        manual_tune::pitch_node node;
        node.pitch = pitch;
        node.conf = confidence;
        _m_tune.set_inpitch(time_end - _detector->get_time(), time_end, node);
    }
    return true;
}

void mx_tune::set_scan_transients(const std::vector<double>& times)
{
    _scan_transients.clear();
    for (double time : times)
        if (std::isfinite(time) && time >= 0.0 && time < 600.0)
            _scan_transients.push_back(time);
    std::sort(_scan_transients.begin(), _scan_transients.end());
    _scan_transients.erase(std::unique(_scan_transients.begin(), _scan_transients.end()), _scan_transients.end());
    _scan_next_time = -1.0;
}

void mx_tune::scan(const float* in, std::int32_t n, float timestamp)
{
    if (!in || n <= 0 || _sample_rate == 0 || !std::isfinite(timestamp) || timestamp < 0.0f)
        return;

    // Float timestamps lose sample precision on longer recordings.
    if (_track && std::abs(_scan_next_time - timestamp) > std::max(0.0001, 2.0 / _sample_rate))
    {
        _scan_transient_detector.reset(_sample_rate, timestamp);
        if (_scan_next_time < 0.0 || timestamp < _scan_next_time)
            _scan_transients.clear();
    }
    for (std::int32_t i = 0; i < n; ++i)
    {
        if (_track)
        {
            double onset;
            if (_scan_transient_detector.push(in[i], onset) && onset < 600.0)
                _scan_transients.push_back(onset);
        }
        float pitch, confidence;
        if (_detect_pitch(in[i], timestamp + static_cast<float>(i) / _sample_rate,
                          pitch, confidence)
            && std::isfinite(pitch) && pitch >= -48.0f && pitch <= 39.0f
            && std::isfinite(confidence) && confidence > 0.0f
            && confidence >= _conf_shift_thresh)
        {
            _inpitch = pitch;
            _conf = confidence;
        }
    }
    if (_track) _scan_next_time = timestamp + static_cast<double>(n) / _sample_rate;
}

void mx_tune::run(float* in, float* out, std::int32_t n, float timestamp)
{
    run_stereo(in, out, nullptr, nullptr, n, timestamp);
}

void mx_tune::run_stereo(float* in, float* out, float* right_in, float* right_out,
                         std::int32_t n, float timestamp)
{
    // Use the right channel as the pitch reference for a left-silent block.
    bool use_right = right_in && right_out;
    if (use_right)
    {
        for (std::int32_t i = 0; i < n; ++i)
        {
            if (std::fabs(in[i]) > 0.00001f)
            {
                use_right = false;
                break;
            }
        }
    }
    for (std::int32_t i = 0; i < n; i++)
    {
        float inpitch;
        float conf;
        if (_samples_since_pitch < _sample_rate)
            ++_samples_since_pitch;

        if (_detect_pitch(use_right ? right_in[i] : in[i],
                          timestamp + static_cast<float>(i) / _sample_rate, inpitch, conf))
        {
            const float elapsed = _sample_rate > 0
                ? static_cast<float>(_samples_since_pitch) / _sample_rate : 0.0f;
            _samples_since_pitch = 0;
            float time_end = timestamp + (float)i / (float)_sample_rate;
            float time_begin = time_end - _detector->get_time();
            const bool valid = std::isfinite(inpitch) && std::isfinite(conf)
                && inpitch >= -48.0f && inpitch <= 39.0f;
            const bool voiced = valid && conf > 0.0f && conf >= _conf_shift_thresh;
            float correction = 0.0f;

            if (voiced)
            {
                _inpitch = inpitch;
                _conf = conf;
                float outpitch = inpitch;
                if (_auto_tune)
                    outpitch += _pitch_motion.correction(inpitch, elapsed, _tune,
                        _drift_correction.load(std::memory_order_relaxed),
                        _vibrato_preservation.load(std::memory_order_relaxed));
                const auto node = _m_tune.get_outpitch(time_begin);
                if (std::isfinite(node.pitch) && node.conf >= _conf_shift_thresh)
                    outpitch = node.pitch;
                correction = outpitch - inpitch;
            }

            if (!voiced) _pitch_motion.unvoiced(elapsed);
            const float applied = _voiced_correction.update(correction, voiced, elapsed);
            // Detectors may return stale pitches for unvoiced frames.
            const float reference = voiced ? inpitch : get_inpitch();
            _shifter->update_shifter_variables(reference, reference + applied);
            _shifter_right->update_shifter_variables(reference, reference + applied);
        }

        out[i] = _delay.process(_shifter->shifter(in[i]));
        if (right_in && right_out)
            right_out[i] = _delay_right.process(_shifter_right->shifter(right_in[i]));
    }
}


void mx_tune::record_midi_to_note(std::int32_t n, float timestamp,
                                const std::list<midi_msg_node>& midi_list,
                                float attack, float release, float amount)
{
    if (!_track)
    {
        return;
    }
    
    float midi_note_off_time = 0;
    for (auto& msg: midi_list)
    {
        if (msg.msg.is_note_on())
        {
            if (_midi_note_on == false)
            {
                _midi_note_on = true;
                _midi_note_off = false;
                _midi_note = msg.msg.get_note();
                _midi_note_on_time = timestamp + (float)msg.sample_position / (float)_sample_rate;
            }
            else
            {
                midi_note_off_time = timestamp + (float)msg.sample_position / (float)_sample_rate;
                if (_midi_note_on_time > midi_note_off_time)
                {
                    _midi_note_on = false;
                    _midi_note_off = false;
                    _midi_note_on_time = 0;
                }
                else
                {
                    std::shared_ptr<manual_tune::tune_node> tune(new manual_tune::tune_node());
                    tune->is_manual = true;
                    tune->time_start = _midi_note_on_time;
                    tune->time_end = midi_note_off_time;
                    tune->pitch_start = _midi_note - 69;
                    tune->pitch_end = _midi_note - 69;
                    tune->attack = attack;
                    tune->release = release;
                    tune->amount = amount;
                    _m_tune.disable_history();
                    _m_tune.add_tune(tune);
                    _m_tune.enable_history();
                    
                    _midi_note_off = false;
                    _midi_note = msg.msg.get_note();
                    _midi_note_on_time = midi_note_off_time;
                }
            }
        }
        
        if (_midi_note_off == false && msg.msg.is_note_off())
        {
            midi_note_off_time = timestamp + (float)msg.sample_position / (float)_sample_rate;
            if (_midi_note_on_time > midi_note_off_time)
            {
                _midi_note_on = false;
                _midi_note_on_time = 0;
            }
            else if (_midi_note_on && msg.msg.get_note() == _midi_note)
            {
                _midi_note_off = true;
            }
        }
        
        if (_midi_note_on && _midi_note_off)
        {
            std::shared_ptr<manual_tune::tune_node> tune(new manual_tune::tune_node());
            tune->is_manual = true;
            tune->time_start = _midi_note_on_time;
            tune->time_end = midi_note_off_time;
            tune->pitch_start = _midi_note - 69;
            tune->pitch_end = _midi_note - 69;
            tune->attack = attack;
            tune->release = release;
            tune->amount = amount;
            _m_tune.disable_history();
            _m_tune.add_tune(tune);
            _m_tune.enable_history();
            
            _midi_note_on = false;
            _midi_note_off = false;
            _midi_note = 0;
            _midi_note_on_time = 0;
        }
    }
}


std::list<mx_tune::midi_msg_node> mx_tune::output_midi_from_note(std::int32_t n, float timestamp)
{
    std::list<midi_msg_node> msg_list;
    float time_begin = timestamp;
    float time_end = timestamp + (float)n / (float)_sample_rate;

    std::list<std::shared_ptr<manual_tune::tune_node> > tune = _m_tune.get_tune(time_begin, time_end);
    for (const auto& i: tune)
    {
        std::int32_t on_sample_position = (i->time_start - timestamp) * (float)_sample_rate;
        std::int32_t off_sample_position = (i->time_end - timestamp) * (float)_sample_rate;
        if (on_sample_position >= 0 && on_sample_position < n)
        {
            midi_msg_node node;
            node.msg.note_on(1, (std::int32_t)i->pitch_start + 69);
            node.sample_position = on_sample_position;
            msg_list.push_back(node);
        }
        
        if (off_sample_position >= 0 && off_sample_position < n)
        {
            midi_msg_node node;
            node.msg.note_off(1, (std::int32_t)i->pitch_start + 69);
            node.sample_position = off_sample_position;
            msg_list.push_back(node);
        }
    }
    return msg_list;
}
    
void mx_tune::_set_detector(std::uint32_t detector_type)
{
    if (detector_type > DETECTOR_TYPE_YIN)
        return;
    _voiced_correction.reset();
    _pitch_motion.reset();
    _samples_since_pitch = 0;
    _inpitch = 0.0f;
    _conf = 0.0f;
    if (detector_type == DETECTOR_TYPE_TALENT)
    {
        _detector.reset(new pitch_detector_talent(_sample_rate));
        _detector->set_vthresh(_conf_detect_thresh);
        _detector->set_aref(_aref);
        _detector->set_freq_range(_det_min_freq, _det_max_freq);
        _detector->set_gate(_det_gate);
        _apply_misc_param();
        _detector_type = detector_type;
    }
    else if (detector_type == DETECTOR_TYPE_YIN_FAST)
    {
        _detector.reset(new pitch_detector_aubio(_sample_rate, "yinfast"));
        _detector->set_vthresh(_conf_detect_thresh);
        _detector->set_aref(_aref);
        _detector->set_freq_range(_det_min_freq, _det_max_freq);
        _detector->set_gate(_det_gate);
        _apply_misc_param();
        _detector_type = detector_type;
    }
    else if (detector_type == DETECTOR_TYPE_YIN)
    {
        _detector.reset(new pitch_detector_aubio(_sample_rate, "yin"));
        _detector->set_vthresh(_conf_detect_thresh);
        _detector->set_aref(_aref);
        _detector->set_freq_range(_det_min_freq, _det_max_freq);
        _detector->set_gate(_det_gate);
        _apply_misc_param();
        _detector_type = detector_type;
    }
}


void mx_tune::_set_shifter(std::uint32_t shifter_type)
{
    auto create = [this, shifter_type]() -> std::shared_ptr<pitch_shifter>
    {
        switch (shifter_type)
        {
            case SHIFTER_TYPE_TALENT: return std::make_shared<pitch_shifter_talent>(_sample_rate);
            case SHIFTER_TYPE_SOUND_TOUCH: return std::make_shared<pitch_shifter_st>(_sample_rate);
            case SHIFTER_TYPE_RUBBERBAND: return std::make_shared<pitch_shifter_rb>(_sample_rate);
            case SHIFTER_TYPE_SMB: return std::make_shared<pitch_shifter_smb>(_sample_rate);
            default: return {};
        }
    };
    auto left = create();
    if (!left)
        return;
    auto right = create();
    _shifter = std::move(left);
    _shifter_right = std::move(right);
    _shifter_type = shifter_type;
    _shifter->set_aref(_aref);
    _shifter_right->set_aref(_aref);
    _shifter->set_mix(_mix);
    _shifter_right->set_mix(_mix);
    _apply_misc_param();
}

std::vector<std::string> mx_tune::_string_split(std::string str, const std::string& key)
{
    std::vector<std::string> out;
    std::string::size_type begin = 0;
    std::string::size_type end = 0;
    while ((end = str.find(key, begin)) != str.npos)
    {
        out.push_back(str.substr(begin, end - begin));
        begin = end + key.size();
    }
    if (begin < str.size())
    {
        out.push_back(str.substr(begin, end));
    }
    
    return out;
}

void mx_tune::_apply_misc_param()
{
    text_readline readline;
    readline.load(_misc.c_str(), _misc.length());
    
    while (1)
    {
        std::string line = readline.read_line();
        if (line.length() == 0)
        {
            break;
        }
        
        std::vector<std::string> v_str = _string_split(line, "=");
        if (v_str.size() < 2)
        {
            continue;
        }
        
        if (_detector->set_misc_param(v_str[0].c_str(), v_str[1].c_str()))
        {
            continue;
        }
        bool shifter_set = _shifter->set_misc_param(v_str[0].c_str(), v_str[1].c_str());
        _shifter_right->set_misc_param(v_str[0].c_str(), v_str[1].c_str());
        if (shifter_set)
        {
            continue;
        }
        
        if (v_str[0] == "delay")
        {
            const auto samples = std::atoi(v_str[1].c_str());
            _delay.set_delay(samples > 0 ? static_cast<std::uint32_t>(samples) : 0);
            _delay_right.set_delay(samples > 0 ? static_cast<std::uint32_t>(samples) : 0);
            continue;
        }
    }
}
