/*
 * Copyright (C) 2022-2023 Liu An Lin <liuanlin-mx@qq.com>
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


#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <algorithm>
#include <cmath>
#include <cstring>

#include "pitch_shifter_smb.h"



pitch_shifter_smb::pitch_shifter_smb(std::uint32_t sample_rate)
    : _aref(440)
    , _sample_rate(sample_rate)
    , _osamp(32)
    , _fft_frame_size(sizeof(_in) / sizeof(_in[0]))
    , _pitch_shift(1)
    , _state(std::make_unique<smb_pitch_shift_state>())
    , _in_idx(0)
    , _out_idx(0)
{
}

pitch_shifter_smb::~pitch_shifter_smb()
{
}

void pitch_shifter_smb::reset()
{
    // The state contains only numeric arrays and scalars. Clear in place so
    // switching algorithms cannot replay audio from a previous selection.
    std::memset(_state.get(), 0, sizeof(*_state));
    std::fill_n(_in, 512, 0.0f);
    std::fill_n(_out, 512, 0.0f);
    _in_idx = _out_idx = 0;
    _pitch_shift = 1.0f;
}

void pitch_shifter_smb::update_shifter_variables(float inpitch, float outpitch)
{
    float pitch_diff = (outpitch - inpitch);
    _pitch_shift = std::isfinite(pitch_diff) ? std::pow(2.0f, std::clamp(pitch_diff, -12.0f, 12.0f) / 12.0f) : 1.0f;
    
    if (_pitch_shift < 0.5)
    {
        _pitch_shift = 0.5;
    }
    if (_pitch_shift > 2)
    {
        _pitch_shift = 2;
    }
}


float pitch_shifter_smb::shifter(float in)
{
    _in[_in_idx] = in;
    _in_idx++;
    if (_in_idx >= sizeof(_in) / sizeof(_in[0]))
    {
        smbPitchShift(*_state, _pitch_shift, sizeof(_in) / sizeof(_in[0]), _fft_frame_size, _osamp, _sample_rate, _in, _out);
        _in_idx = 0;
        _out_idx = 0;
    }
    
    if (_out_idx < sizeof(_out) / sizeof(_out[0]))
    {
        std::uint32_t out_idx = _out_idx;
        if (++_out_idx >= sizeof(_out) / sizeof(_out[0]))
        {
            _out_idx = 0;
        }
        return _out[out_idx];
    }
    return 0;
}
