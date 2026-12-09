#pragma once

// The call screen's living background takes its colours from the peer's
// picture (M5 spec §3.1): one hue, the picture's main one, laid out as four
// clean tones from dark to light in the band of Sup's own emerald - the hue
// from the pixels, lightness and saturation from the rule, so a muddy picture
// never makes a muddy background. Grey, black, white or a tiny colour patch
// give no palette at all, and the page stays emerald.
//
// Plain C++11, no WinRT: host-tested (tst_data).

#include <stdint.h>

namespace sup { namespace data {

// bgra: width * height pixels, B G R A bytes (BitmapPixelFormat::Bgra8,
// straight alpha). True and out = four 0xRRGGBB, darkest first; false: the
// picture has no clean colour.
bool callPalette(const uint8_t *bgra, int width, int height, uint32_t out[4]);

}} // namespace sup::data
