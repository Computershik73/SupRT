// The live tile's pictures (design 2026-11-12 §3): a wide card per chat and
// the counter of the medium and small tiles, as PNGs the tile shows.
//
// - Direct2D + DirectWrite + WIC, not XAML: supd has no XAML, and the core
//   runs in both (the app and supd). Win32 COM, no WinRT (the core's rule).
//   Drawn on a Direct3D 11 device and read back: the phone's Direct2D has no
//   software target (a WIC render target failed with 0x8899000B on the Lumia).
// - One picture fits every Start: the accent, a photo (8.1), W10M's
//   see-through tiles. So what is "coloured" inside a white shape - the
//   letters, the line under the name, the media icons - is a hole (alpha 0)
//   showing the tile's background; Sup never needs the accent. Drawn as two
//   layers, the white and the holes, then white x (1 - hole) per pixel:
//   exact on every edge, unlike drawing "transparent" over white.
// - Drawn at scale 240 (744x360, 360, 170): the tile scales down itself, and
//   supd does not know the screen.
// - Sizes are the mock-up's (units of 0.8 tile px) x 3.
// - COM: the constructor initialises the calling thread (MTA); every call,
//   and the destructor, stays on that thread (destroyed on another, it
//   released its factories after their apartment was gone - a crash).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "tile/tilestate.h"

namespace sup::tile {

// A decoded picture, premultiplied BGRA rows (for tests and checks).
struct Pixels {
    int width = 0, height = 0;
    std::vector<uint8_t> bgra;
    uint8_t alpha(int x, int y) const { return bgra[(size_t(y) * width + x) * 4 + 3]; }
};
Pixels readPng(const std::string &path);  // empty on failure; the calling thread has COM

class Renderer {
public:
    static const int kWide = 744, kTall = 360;  // the wide tile; kTall is the medium too
    static const int kMedium = 360, kSmall = 170;

    Renderer();
    ~Renderer();
    Renderer(const Renderer &) = delete;
    Renderer &operator=(const Renderer &) = delete;

    bool ok() const { return ok_; }
    const std::string &error() const { return error_; }

    // `avatar`: the chat's picture file, "" for WhatsApp's default one.
    bool drawCard(const Card &card, const std::string &avatar, const std::string &out);
    // The bubble and the count, `size` kMedium or kSmall; over 99 is "99+".
    bool drawCount(int64_t unread, int size, const std::string &out);

private:
    struct Impl;
    Impl *d_;
    bool ok_ = false;
    std::string error_;
};

} // namespace sup::tile
