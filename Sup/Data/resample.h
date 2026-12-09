#pragma once

// Sample rate conversion for a call's audio (voip plan V2): the phone's audio
// engine runs at its own rate (48 kHz on most), a call at 16 kHz both ways.
// A windowed-sinc low-pass (Blackman window, cut at 0.45 of the lower rate,
// 16 zero crossings each side) evaluated at each output's fractional position
// from a table of 256 phases per input sample: no aliasing worth hearing going
// down, no images going up, and no sin() per tap on a phone's audio thread.
//
// A stream: the state between calls is kept, so chunks of any size give the
// same samples as the whole (tst_chat Resample.ChunksEqualWhole). The output
// lags the input by half the filter (under 2 ms at 48 kHz); the first output
// is due at once, so n inputs give about n * outRate / inRate outputs.
//
// Plain C++11, no WinRT; one thread at a time.

#include <stddef.h>

#include <vector>

namespace sup { namespace data {

class Resampler
{
public:
    Resampler(int inRate, int outRate);
    void process(const float *in, size_t n, std::vector<float> &out);  // appends

private:
    double _step;               // input samples per output sample
    int _half;                  // filter half-width, input samples
    std::vector<float> _table;  // the kernel at 1/kPhases steps over [-half, half]
    std::vector<float> _buf;    // input not yet behind every future output
    double _pos;                // the next output's centre, an index into _buf
};

}} // namespace sup::data
