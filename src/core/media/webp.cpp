#include "pch_qt.h"
#include "media/webp.h"

#include "media/lovit.h"

#include <new>

namespace wa { namespace media {
namespace {

// Буфер и разборщик LovitWebP - отпускаются их же функциями на любом пути,
// и когда копия в QByteArray не нашла памяти (std::bad_alloc).
class LovitPixels
{
public:
    LovitPixels(const WebPApi *api, unsigned char *pixels) : api_(api), pixels_(pixels) {}
    // Освобождать своим способом нельзя: у libwebp свой распределитель.
    ~LovitPixels() { if (pixels_) api_->freePixels(pixels_); }
    const unsigned char *get() const { return pixels_; }

private:
    const WebPApi *api_;
    unsigned char *pixels_;

    LovitPixels(const LovitPixels &);
    LovitPixels &operator=(const LovitPixels &);
};

class LovitAnim
{
public:
    LovitAnim(const WebPApi *api, void *handle) : api_(api), handle_(handle) {}
    ~LovitAnim() { if (handle_) api_->animClose(handle_); }
    void *get() const { return handle_; }

private:
    const WebPApi *api_;
    void *handle_;

    LovitAnim(const LovitAnim &);
    LovitAnim &operator=(const LovitAnim &);
};

Pixels decode(const WebPApi *api, const QByteArray &data, int maxSide)
{
    Pixels out;
    const unsigned char *bytes = reinterpret_cast<const unsigned char *>(data.constData());
    const int side = maxSide > 0 ? maxSide : 0;
    const bool animated = api->isAnimated(bytes, data.size()) != 0;
    // Заявленный размер - до разбора (см. заголовок).
    if (!webpSizeSane(api, data, animated ? qint64(kMaxAnimatedWebPPixels) : qint64(kMaxWebPPixels)))
        return out;
    int width = 0;
    int height = 0;
    if (!animated) {
        LovitPixels pixels(api, api->decodeScaled(bytes, data.size(), side, &width, &height));
        if (!pixels.get() || width <= 0 || height <= 0)
            return out;
        out.bgra = QByteArray(reinterpret_cast<const char *>(pixels.get()), width * height * 4);
        out.width = width;
        out.height = height;
        return out;
    }
    // Движущийся libwebp неподвижным разбором не открывает: тогда - его
    // первый кадр (стикер при выключенном движении).
    int frames = 0;
    int loops = 0;
    LovitAnim anim(api, api->animOpen(bytes, data.size(), side, &width, &height, &frames, &loops));
    if (!anim.get() || width <= 0 || height <= 0)
        return out;
    QByteArray frame(width * height * 4, '\0');
    if (api->animNext(anim.get(), reinterpret_cast<unsigned char *>(frame.data())) < 0)
        return out;
    out.width = width;
    out.height = height;
    out.bgra = frame;
    return out;
}

} // namespace

bool isWebP(const QByteArray &data)
{
    return data.size() >= 12 && data.startsWith("RIFF") && data.mid(8, 4) == "WEBP";
}

bool webpSizeSane(const WebPApi *api, const QByteArray &data, qint64 maxPixels)
{
    // Заголовок проверяет сама библиотека (lovit_webp_size - WebPGetInfo).
    if (!api || data.isEmpty())
        return false;
    int width = 0;
    int height = 0;
    if (api->size(reinterpret_cast<const unsigned char *>(data.constData()), data.size(), &width, &height) == 0)
        return false;
    return width > 0 && height > 0 && qint64(width) * qint64(height) <= maxPixels;
}

Pixels decodeWebP(const WebPApi *api, const QByteArray &data, int maxSide)
{
    if (!api || !isWebP(data))
        return Pixels();
    try {
        return decode(api, data, maxSide);
    } catch (const std::bad_alloc &) {
        // Памяти на копию нет - картинки тоже нет; буферы уже отпущены.
        return Pixels();
    }
}

}} // namespace wa::media
