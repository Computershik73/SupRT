#include "chat/sticker.h"

#include <memory>

#include <stb_image_write.h>
#include <webp/demux.h>

namespace sup::sticker {

bool toPng(const Bytes &webp, Bytes *png, std::string *error)
{
    WebPData data;
    data.bytes = webp.data();
    data.size = webp.size();
    WebPAnimDecoderOptions options;
    if (!WebPAnimDecoderOptionsInit(&options)) {
        if (error) *error = "libwebp version mismatch";
        return false;
    }
    options.color_mode = MODE_RGBA;
    options.use_threads = 0;
    // The animation decoder reads still WebP too: one frame.
    std::unique_ptr<WebPAnimDecoder, void (*)(WebPAnimDecoder *)> dec(WebPAnimDecoderNew(&data, &options),
                                                                       WebPAnimDecoderDelete);
    WebPAnimInfo info;
    uint8_t *rgba = nullptr;
    int timestamp = 0;
    if (!dec || !WebPAnimDecoderGetInfo(dec.get(), &info) || !WebPAnimDecoderGetNext(dec.get(), &rgba, &timestamp)) {
        if (error) *error = "not a WebP picture";
        return false;
    }
    png->clear();
    const int w = int(info.canvas_width), h = int(info.canvas_height);
    const int ok = stbi_write_png_to_func(
        [](void *ctx, void *bytes, int size) {
            Bytes *out = static_cast<Bytes *>(ctx);
            out->insert(out->end(), static_cast<uint8_t *>(bytes), static_cast<uint8_t *>(bytes) + size);
        },
        png, w, h, 4, rgba, w * 4);
    if (!ok) {
        if (error) *error = "PNG not written";
        return false;
    }
    return true;
}

} // namespace sup::sticker
