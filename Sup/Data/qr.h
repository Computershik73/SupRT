#pragma once

// The login QR (spec §8.3): State.qr -> modules (qrcodegen, Shared/qr) -> a
// BGRA raster for a WriteableBitmap, built at its final pixel size. Each
// module is a whole number of pixels: XAML scales an Image bilinearly (no
// nearest-neighbour mode on 8.1), and blurred module edges make a phone's
// camera miss the code.
//
// Plain C++11, no WinRT; microseconds of work, fine on the UI thread.

#include <stdint.h>

#include <string>
#include <vector>

namespace sup { namespace data {

struct QrModules
{
    QrModules() : size(0) {}

    int size;                   // modules per side
    std::vector<uint8_t> dark;  // size*size, by rows; 1 = dark
};

// ECC low (bigger modules on a small screen), boosted when it fits; false if
// the text does not fit any version.
bool encodeQr(const std::string &text, QrModules *out);

// Module = targetPx / (size + 2*quietModules) whole pixels, at least 1; the
// side is that times (size + 2*quietModules). Dark 0xFF000000, light 0xFFFFFFFF.
void rasterizeQr(const QrModules &q, int targetPx, int quietModules, std::vector<uint32_t> *bgra, int *sidePx);

}} // namespace sup::data
