#include "Data/callpalette.h"

#include <math.h>

namespace sup { namespace data {

namespace {

const int kBins = 36;              // 10 degrees each
const double kMinShare = 0.08;     // fewer coloured pixels than this: no palette
const double kVoteSaturation = 0.25;
const double kVoteLightMin = 0.12;
const double kVoteLightMax = 0.88;
const double kSaturation = 0.85;
// Sup's emerald band (kSupPalette's lightness, darkest first).
const double kLightness[4] = { 0.16, 0.22, 0.30, 0.48 };
// Dark tones of an orange or yellow hue read as brown or olive: they take a
// deep red-orange instead.
const double kMuddyFrom = 20, kMuddyTo = 60, kDeepWarm = 12;

void toHsl(double r, double g, double b, double &h, double &s, double &l)
{
    const double mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
    const double mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
    const double d = mx - mn;
    l = (mx + mn) / 2;
    s = d == 0 ? 0 : d / (1 - fabs(2 * l - 1));
    if (d == 0)
        h = 0;
    else if (mx == r)
        h = 60 * fmod((g - b) / d + 6, 6.0);
    else if (mx == g)
        h = 60 * ((b - r) / d + 2);
    else
        h = 60 * ((r - g) / d + 4);
}

uint32_t fromHsl(double h, double s, double l)
{
    const double c = (1 - fabs(2 * l - 1)) * s;
    const double hp = fmod(h, 360.0) / 60;
    const double x = c * (1 - fabs(fmod(hp, 2.0) - 1));
    double r = 0, g = 0, b = 0;
    if (hp < 1) { r = c; g = x; }
    else if (hp < 2) { r = x; g = c; }
    else if (hp < 3) { g = c; b = x; }
    else if (hp < 4) { g = x; b = c; }
    else if (hp < 5) { r = x; b = c; }
    else { r = c; b = x; }
    const double m = l - c / 2;
    const uint32_t R = uint32_t((r + m) * 255 + 0.5), G = uint32_t((g + m) * 255 + 0.5), B = uint32_t((b + m) * 255 + 0.5);
    return (R << 16) | (G << 8) | B;
}

} // namespace

bool callPalette(const uint8_t *bgra, int width, int height, uint32_t out[4])
{
    if (bgra == 0 || width <= 0 || height <= 0)
        return false;
    double weight[kBins] = {};
    double sinSum[kBins] = {}, cosSum[kBins] = {};
    int opaque = 0, voters = 0;
    const double rad = 3.14159265358979 / 180;
    for (int i = 0; i < width * height; ++i)
    {
        const uint8_t *p = bgra + i * 4;
        if (p[3] < 128)
            continue;
        ++opaque;
        double h, s, l;
        toHsl(p[2] / 255.0, p[1] / 255.0, p[0] / 255.0, h, s, l);
        if (s < kVoteSaturation || l < kVoteLightMin || l > kVoteLightMax)
            continue;
        ++voters;
        const int bin = int(h / 10) % kBins;
        weight[bin] += s;
        sinSum[bin] += s * sin(h * rad);
        cosSum[bin] += s * cos(h * rad);
    }
    if (opaque == 0 || voters < kMinShare * opaque)
        return false;

    // The winning bin with its two neighbours; its hue the weighted circular mean.
    int best = 0;
    double bestWeight = -1;
    for (int i = 0; i < kBins; ++i)
    {
        const double w = weight[(i + kBins - 1) % kBins] + weight[i] + weight[(i + 1) % kBins];
        if (w > bestWeight)
        {
            bestWeight = w;
            best = i;
        }
    }
    double sn = 0, cs = 0;
    for (int k = -1; k <= 1; ++k)
    {
        const int bin = (best + k + kBins) % kBins;
        sn += sinSum[bin];
        cs += cosSum[bin];
    }
    double hue = atan2(sn, cs) / rad;
    if (hue < 0)
        hue += 360;

    for (int i = 0; i < 4; ++i)
    {
        const double h = i < 2 && hue >= kMuddyFrom && hue < kMuddyTo ? kDeepWarm : hue;
        out[i] = fromHsl(h, kSaturation, kLightness[i]);
    }
    return true;
}

}} // namespace sup::data
