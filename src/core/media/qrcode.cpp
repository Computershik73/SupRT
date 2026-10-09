#include "pch_qt.h"
#include "media/qrcode.h"

#include "wa/coreapi.h"

namespace wa { namespace media {
namespace {

const int kBorder = 4;

} // namespace

QByteArray qrPixels(const QString &text, int modulePixels, int *side)
{
    if (side)
        *side = 0;
    if (!coreLoaded() || text.isEmpty() || modulePixels <= 0)
        return QByteArray();
    const QByteArray utf8 = text.toUtf8();
    int size = 0;
    unsigned char *modules = core().wa_qr_encode(utf8.constData(), &size);
    if (!modules)
        return QByteArray();
    if (size <= 0) {
        core().wa_free(modules);
        return QByteArray();
    }
    const QByteArray bits(reinterpret_cast<const char *>(modules), size * size);
    core().wa_free(modules);

    const int total = (size + kBorder * 2) * modulePixels;
    QByteArray pixels(total * total, char(255));
    for (int y = 0; y < total; ++y) {
        const int my = y / modulePixels - kBorder;
        if (my < 0 || my >= size)
            continue;
        for (int x = 0; x < total; ++x) {
            const int mx = x / modulePixels - kBorder;
            if (mx >= 0 && mx < size && bits.at(my * size + mx) != 0)
                pixels[y * total + x] = 0;
        }
    }
    if (side)
        *side = total;
    return pixels;
}

}} // namespace wa::media
