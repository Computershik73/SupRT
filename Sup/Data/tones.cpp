#include "Data/tones.h"

#include <math.h>

namespace sup { namespace data {

namespace {

const int kRate = 16000;
const int kOn = kRate;           // 1 s
const int kPeriod = 5 * kRate;   // 1 s on, 4 s off
const double kHz = 425;
const double kAmp = 0.25 * 32767;
const double kPi = 3.14159265358979323846;

} // namespace

Ringback::Ringback() : _sample(0)
{
}

void Ringback::next(int16_t *frame)
{
    for (int i = 0; i < 960; ++i, ++_sample)
    {
        const int64_t inPeriod = _sample % kPeriod;
        frame[i] = inPeriod < kOn ? static_cast<int16_t>(kAmp * sin(2 * kPi * kHz * double(inPeriod) / kRate)) : 0;
    }
}

}} // namespace sup::data
