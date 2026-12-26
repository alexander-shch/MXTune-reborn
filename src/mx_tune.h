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


#ifndef __AUTOTALENT2_H__
#define __AUTOTALENT2_H__
#include <atomic>
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <list>
#include <vector>
#include "ring_buffer.h"
#include "pitch_detector.h"
#include "pitch_shifter.h"
#include "auto_tune.h"
#include "voiced_correction.h"
#include "pitch_motion.h"
#include "vocal_analysis.h"
#include "manual_tune.h"
#include "midi_msg.h"
#include "delay.h"

class text_readline
{
public:
    text_readline();
    ~text_readline();
    
private:
    text_readline(const text_readline&);
    text_readline& operator=(const text_readline&);
public:
    void load(const char *text, std::uint32_t len);
    std::string read_line();
    std::string look_line();
    
private:
    const char *_skip_space(const char *str, const char *end);
    
private:
    const char *_text;
    std::uint32_t _len;
    const char *_cur;
};


class mx_tune
{
public:
    enum
    {
        DETECTOR_TYPE_TALENT = 0,
        DETECTOR_TYPE_YIN_FAST = 1,
        DETECTOR_TYPE_YIN = 2,
    };
    
    enum
    {
        SHIFTER_TYPE_TALENT = 0,
        SHIFTER_TYPE_SOUND_TOUCH = 1,
        SHIFTER_TYPE_RUBBERBAND = 2,
        SHIFTER_TYPE_SMB = 3,
    };
    
    
public:
    struct midi_msg_node
    {
        midi_msg msg;
        std::int32_t sample_position;
    };
    
public:
    explicit mx_tune(std::uint32_t sample_rate);
    ~mx_tune();
    
public:
    void set_detector(std::uint32_t detector_type);
    void set_shifter(std::uint32_t shifter_type);
    std::uint32_t get_detector_type() const { return _detector_type; }
    std::uint32_t get_shifter_type() const { return _shifter_type; }
    // Call while processing is stopped. Subsequent algorithm selection reuses
    // these instances without allocating or destroying DSP objects.
    void prepare_realtime_algorithms();
    using shifter_pair = std::array<std::shared_ptr<pitch_shifter>, 2>;
    static shifter_pair prepare_soundtouch_pair(std::uint32_t sample_rate, const std::string& misc);
    // The caller retains the old pair for destruction off the audio thread.
    void replace_soundtouch_pair(shifter_pair& replacement) noexcept;
    void set_output_delay(std::uint32_t samples)
    {
        if (_delay.get_delay() != samples) { _delay.set_delay(samples); _delay_right.set_delay(samples); }
    }
    
    void set_sample_rate(std::uint32_t sample_rate);
    
    void set_aref(float aref);
    void set_mix(float mix);
    void set_misc_param(const std::string& misc);
    
    void set_at_note(int notes[12]);
    void set_at_pull(float pull);
    void set_at_fixed(float fixed);
    void set_at_shift(float shift);
    void set_at_smooth(float smooth);
    void set_at_amount(float amount);
    void set_at_scwarp(int scwarp);
    void set_drift_correction(float value) { _drift_correction.store(value, std::memory_order_relaxed); }
    void set_vibrato_preservation(float value) { _vibrato_preservation.store(value, std::memory_order_relaxed); }
    
    float get_latency() { return _shifter->get_latency() + _delay.get_delay(); }
    float get_inpitch() const { return _inpitch.load(std::memory_order_relaxed); }
    
    float get_conf() const { return _conf.load(std::memory_order_relaxed); }
    float get_conf_shift_thresh() const { return _conf_shift_thresh.load(std::memory_order_relaxed); }
    void set_conf_shift_thresh(float thresh);
    void set_conf_detect_thresh(float thresh);
    void set_detect_freq_range(float min_freq, float max_freq);
    void set_detect_gate(float db);
    
    void enable_auto_tune(bool b) { _auto_tune = b; }
    manual_tune& get_manual_tune() { return _m_tune; }
    void enable_track(bool b) { _track = b; }
    
    void clear_note();
    void clear_pitch();
    
    void enable_history();
    void disable_history();
    void undo();
    void redo();
    
    void snap_key(float time_min_len, float time_max_interval, float attack, float release, float amount);
    void snap_to_inpitch();
    
    std::list<std::pair<manual_tune::pitch_node, float> > get_outpitch(float time_begin, float time_end);
    
    // Detection only. Use a separate instance for offline scans. Tracking must
    // be enabled to store the contour in the manual tune.
    void scan(const float* in, std::int32_t n, float timestamp = 0.0f);
    const std::vector<double>& get_scan_transients() const { return _scan_transients; }
    void set_scan_transients(const std::vector<double>& times);
    void run(float *in, float *out, std::int32_t n, float timestamp = 0.0);
    // Both channels follow the left pitch, or the right when the left is silent.
    void run_stereo(float* left_in, float* left_out, float* right_in, float* right_out,
                    std::int32_t n, float timestamp = 0.0);
    
    void record_midi_to_note(std::int32_t n, float timestamp,
                                const std::list<midi_msg_node>& midi_list,
                                float attack = 0.02, float release = 0.02, float amount = 0.7);
    std::list<midi_msg_node> output_midi_from_note(std::int32_t n, float timestamp);
    
private:
    bool _detect_pitch(float sample, float time_end, float& pitch, float& confidence);
    void _set_detector(std::uint32_t detector_type);
    void _set_shifter(std::uint32_t shifter_type);
    std::vector<std::string> _string_split(std::string str, const std::string& key);
    void _apply_misc_param();
    
private:
    auto_tune _tune;
    manual_tune _m_tune;
    
    std::uint32_t _detector_type;
    std::shared_ptr<pitch_detector> _detector;
    std::uint32_t _shifter_type;
    std::shared_ptr<pitch_shifter> _shifter;
    std::shared_ptr<pitch_shifter> _shifter_right;
    std::array<std::shared_ptr<pitch_detector>, 3> _prepared_detectors;
    std::array<std::array<std::shared_ptr<pitch_shifter>, 2>, 4> _prepared_shifters;
    bool _algorithms_prepared = false;
    float _mix = 1.0f;
    
    delay _delay;
    delay _delay_right;
    
    float _aref;
    std::string _misc;
    std::uint32_t _sample_rate;
    std::uint32_t _noverlap;
    std::atomic<float> _inpitch;
    std::atomic<float> _conf;
    voiced_correction _voiced_correction;
    pitch_motion _pitch_motion;
    vocal_analysis::transient_detector _scan_transient_detector;
    std::vector<double> _scan_transients;
    double _scan_next_time = -1.0;
    std::atomic<float> _drift_correction {0.0f};
    std::atomic<float> _vibrato_preservation {0.0f};
    std::uint32_t _samples_since_pitch = 0;
    std::uint32_t _detector_warmup_samples = 0;
    float _conf_detect_thresh;
    std::atomic<float> _conf_shift_thresh;
    float _det_min_freq;
    float _det_max_freq;
    float _det_gate;
    
    bool _track;
    bool _auto_tune;
    
    std::int32_t _notes[12];
    
    
    /* midi record */
    bool _midi_note_on;
    bool _midi_note_off;
    float _midi_note_on_time;
    std::int32_t _midi_note;
};

#endif
