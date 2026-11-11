#include "Data/noisemath.h"

#include <math.h>

namespace sup { namespace data {

const uint32_t kSupPalette[4] = { 0x054C43, 0x086458, 0x0D8271, 0x3FB39C };
const uint32_t kErrorPalette[4] = { 0x7A0A0A, 0xB4300D, 0xE5481B, 0xFF7A36 };

void paletteFloats(const uint32_t rgb[4], float out[16])
{
    for (int i = 0; i < 4; ++i)
    {
        out[i * 4 + 0] = ((rgb[i] >> 16) & 0xFF) / 255.0f;
        out[i * 4 + 1] = ((rgb[i] >> 8) & 0xFF) / 255.0f;
        out[i * 4 + 2] = (rgb[i] & 0xFF) / 255.0f;
        out[i * 4 + 3] = 1.0f;
    }
}

double expoEaseOut(double t, double exponent)
{
    if (t <= 0)
        return 0;
    if (t >= 1)
        return 1;
    return 1 - (exp(exponent * (1 - t)) - 1) / (exp(exponent) - 1);
}

float revealRadius(double elapsedSec, float fullRadius)
{
    return static_cast<float>(fullRadius * expoEaseOut(elapsedSec / kRevealSeconds, 6));
}

float concealRadius(double elapsedSec, float fullRadius)
{
    return revealRadius(kRevealSeconds - elapsedSec, fullRadius);
}

float farCorner(float cx, float cy, float w, float h)
{
    const float dx = cx > w - cx ? cx : w - cx;
    const float dy = cy > h - cy ? cy : h - cy;
    return sqrtf(dx * dx + dy * dy);
}

double fieldTime(double seconds)
{
    return fmod(seconds * 0.4 * 0.375, 5780.0);
}

float paletteMix(double sinceChangeSec)
{
    if (sinceChangeSec <= 0)
        return 0;
    if (sinceChangeSec >= 0.8)
        return 1;
    return static_cast<float>(sinceChangeSec / 0.8);
}

FramePacer::FramePacer()
    : sync_(1), skip_(kPaceWarmup), count_(0), sum_(0), slowFrames_(0)
{
}

int FramePacer::frame(double seconds)
{
    if (skip_ > 0) {
        --skip_;
        return sync_;
    }
    if (sync_ == 2) {
        if (++slowFrames_ >= kPaceProbeFrames)
            change(1);
        return sync_;
    }
    sum_ += seconds;
    if (++count_ == kPaceWindow) {
        const bool behind = sum_ / count_ > kPaceSlowSeconds;
        count_ = 0;
        sum_ = 0;
        if (behind)
            change(2);
    }
    return sync_;
}

void FramePacer::change(int sync)
{
    sync_ = sync;
    skip_ = kPaceSettle;
    count_ = 0;
    sum_ = 0;
    slowFrames_ = 0;
}

}} // namespace sup::data
