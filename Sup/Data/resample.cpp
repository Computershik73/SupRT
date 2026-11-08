#include "Data/resample.h"

#include <math.h>

#include <algorithm>

namespace sup { namespace data {

namespace {

const int kPhases = 256;
const int kCrossings = 16;
const double kPi = 3.14159265358979323846;

} // namespace

Resampler::Resampler(int inRate, int outRate)
    : _step(double(inRate) / outRate), _pos(0)
{
    const double fc = 0.45 * std::min(inRate, outRate) / inRate;  // cycles per input sample
    _half = static_cast<int>(ceil(kCrossings / (2 * fc)));
    _table.resize(size_t(2 * _half * kPhases + 1));
    for (size_t i = 0; i < _table.size(); ++i)
    {
        const double t = double(i) / kPhases - _half;
        const double x = 2 * fc * t;
        const double sinc = x == 0 ? 1.0 : sin(kPi * x) / (kPi * x);
        const double w = 0.42 + 0.5 * cos(kPi * t / _half) + 0.08 * cos(2 * kPi * t / _half);
        _table[i] = static_cast<float>(2 * fc * sinc * w);
    }
    // Two half-widths of silence ahead of the stream: the first output is
    // centred half a filter before the first input, so it is due with that
    // input, and every output lags by half a filter.
    _buf.assign(size_t(2 * _half), 0.0f);
    _pos = _half;
}

void Resampler::process(const float *in, size_t n, std::vector<float> &out)
{
    _buf.insert(_buf.end(), in, in + n);
    const double end = double(_buf.size());
    while (_pos + _half < end)
    {
        const int first = static_cast<int>(floor(_pos - _half)) + 1;
        const int last = static_cast<int>(floor(_pos + _half));
        double acc = 0;
        for (int j = std::max(first, 0); j <= last; ++j)
        {
            const double k = (_pos - j + _half) * kPhases;  // kernel index of x[j]
            const size_t i = static_cast<size_t>(k);
            const double frac = k - double(i);
            const float a = _table[i];
            const float b = i + 1 < _table.size() ? _table[i + 1] : 0.0f;
            acc += _buf[size_t(j)] * (a + (b - a) * frac);
        }
        out.push_back(static_cast<float>(acc));
        _pos += _step;
    }
    // Drop what no future output reaches; positions move with it, exactly.
    const int keep = static_cast<int>(floor(_pos - _half));
    if (keep > 0)
    {
        _buf.erase(_buf.begin(), _buf.begin() + std::min<size_t>(size_t(keep), _buf.size()));
        _pos -= keep;
    }
}

}} // namespace sup::data
