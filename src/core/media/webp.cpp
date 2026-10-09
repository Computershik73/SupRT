#include "pch_qt.h"
#include "media/webp.h"

#include "media/lovit.h"

namespace wa { namespace media {

bool isWebP(const QByteArray &data)
{
    return data.size() >= 12 && data.startsWith("RIFF") && data.mid(8, 4) == "WEBP";
}

Pixels decodeWebP(const WebPApi *api, const QByteArray &data, int maxSide)
{
    Pixels out;
    if (!api || !isWebP(data))
        return out;
    const unsigned char *bytes = reinterpret_cast<const unsigned char *>(data.constData());
    int width = 0;
    int height = 0;
    unsigned char *pixels = api->decodeScaled(bytes, data.size(), maxSide > 0 ? maxSide : 0, &width, &height);
    if (!pixels) {
        // Движущийся libwebp неподвижным разбором не открывает: тогда -
        // его первый кадр (стикер при выключенном движении).
        if (api->isAnimated(bytes, data.size()) == 0)
            return out;
        int frames = 0;
        int loops = 0;
        void *anim = api->animOpen(bytes, data.size(), maxSide > 0 ? maxSide : 0, &width, &height, &frames, &loops);
        if (!anim)
            return out;
        if (width > 0 && height > 0) {
            QByteArray frame(width * height * 4, '\0');
            if (api->animNext(anim, reinterpret_cast<unsigned char *>(frame.data())) >= 0) {
                out.width = width;
                out.height = height;
                out.bgra = frame;
            }
        }
        api->animClose(anim);
        return out;
    }
    if (width > 0 && height > 0) {
        out.width = width;
        out.height = height;
        out.bgra = QByteArray(reinterpret_cast<const char *>(pixels), width * height * 4);
    }
    // Освобождать своим способом нельзя: у libwebp свой распределитель.
    api->freePixels(pixels);
    return out;
}

}} // namespace wa::media
