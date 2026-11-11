// Stickers for the app's eyes. SupRT only: Sup's MeeGo showed WebP through Qt;
// WinRT 8.1 decodes no WebP, so the core makes a sticker PNG (its first frame
// when animated: the app shows no animation) - sup_image_webp_to_png,
// Shared/sup_core.h. Plain functions, no state, any thread.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace sup::sticker {

using Bytes = std::vector<uint8_t>;

// A WebP, still or animated -> PNG with its alpha. False with *error.
bool toPng(const Bytes &webp, Bytes *png, std::string *error);

} // namespace sup::sticker
