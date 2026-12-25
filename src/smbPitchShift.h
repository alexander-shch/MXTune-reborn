#pragma once

// State belongs to one pitch shifter so instances and channels cannot share audio.
struct smb_pitch_shift_state
{
    static constexpr int max_frame_length = 8192;
    float in_fifo[max_frame_length]{};
    float out_fifo[max_frame_length]{};
    float fft_workspace[2 * max_frame_length]{};
    float last_phase[max_frame_length / 2 + 1]{};
    float sum_phase[max_frame_length / 2 + 1]{};
    float output_accum[2 * max_frame_length]{};
    float ana_freq[max_frame_length]{};
    float ana_magn[max_frame_length]{};
    float syn_freq[max_frame_length]{};
    float syn_magn[max_frame_length]{};
    long rover = 0;
};

void smbPitchShift(smb_pitch_shift_state& state, float pitchShift, long numSampsToProcess,
                   long fftFrameSize, long osamp, float sampleRate, float* indata, float* outdata);
