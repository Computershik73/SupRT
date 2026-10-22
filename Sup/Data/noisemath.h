#pragma once

// The arithmetic of Sup's living background (spec §8.5, the setup spec of
// WhatsAppUWP): palettes, the reveal circle's growth, the noise field's
// clock. Kept here, apart from Direct3D, so the host tests pin the curves the
// render thread draws by.
//
// Plain C++11, no WinRT.

#include <stdint.h>

namespace sup { namespace data {

// Sup's emerald (theme::emerald of Sup for MeeGo plus a light highlight) and
// the red-orange "no network" set, darkest first.
extern const uint32_t kSupPalette[4];
extern const uint32_t kErrorPalette[4];

// 0xRRGGBB x4 -> RGBA floats x4 (alpha 1), the shader's constant layout.
void paletteFloats(const uint32_t rgb[4], float out[16]);

// WinRT's ExponentialEase in EaseOut: 1 - (e^(k(1-t)) - 1) / (e^k - 1), t clamped to [0, 1].
double expoEaseOut(double t, double exponent);

// The reveal circle after elapsedSec: fullRadius over 0.8 s, easing out (exponent 6).
float revealRadius(double elapsedSec, float fullRadius);
const double kRevealSeconds = 0.8;

// From (cx, cy) to the farthest corner of a w x h panel: the radius that
// covers it all.
float farCorner(float cx, float cy, float w, float h);

// The field's time after `seconds` of wall clock (speed 0.4 x 0.375 per
// second, as MeeTube's PerlinBackground), wrapped at 5780: the noise repeats
// every 289 on each axis and the field moves by t*0.5, t*0.35, t*0.2, so at
// 5780 every offset is a whole period - no seam, and a float keeps its
// precision however long the app runs.
double fieldTime(double seconds);

// Palette cross-fade after a change: 0 -> 1, linear over 0.8 s.
float paletteMix(double sinceChangeSec);

}} // namespace sup::data
