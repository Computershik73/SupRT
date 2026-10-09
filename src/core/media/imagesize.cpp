#include "pch_qt.h"
#include "media/imagesize.h"

namespace wa { namespace media {
namespace {

int be16(const QByteArray &d, int at)
{
    return (int(uchar(d.at(at))) << 8) | int(uchar(d.at(at + 1)));
}

int le16(const QByteArray &d, int at)
{
    return int(uchar(d.at(at))) | (int(uchar(d.at(at + 1))) << 8);
}

qint64 be32(const QByteArray &d, int at)
{
    return (qint64(uchar(d.at(at))) << 24) | (qint64(uchar(d.at(at + 1))) << 16)
         | (qint64(uchar(d.at(at + 2))) << 8) | qint64(uchar(d.at(at + 3)));
}

qint64 le32signed(const QByteArray &d, int at)
{
    const quint32 v = quint32(uchar(d.at(at))) | (quint32(uchar(d.at(at + 1))) << 8)
                    | (quint32(uchar(d.at(at + 2))) << 16) | (quint32(uchar(d.at(at + 3))) << 24);
    return qint64(qint32(v));
}

// Маркеры SOF0..SOF15, кроме DHT (C4), JPG (C8) и DAC (CC): в них - высота и
// ширина кадра.
bool isFrameMarker(int m)
{
    return m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC;
}

bool jpegSize(const QByteArray &d, int *width, int *height)
{
    int at = 2;
    while (at + 4 <= d.size()) {
        // Мусор между сегментами libjpeg (а с ним и WIC) пропускает до
        // следующего FF - и мы, иначе такой JPEG прошёл бы мимо проверки.
        while (at < d.size() && uchar(d.at(at)) != 0xFF)
            ++at;
        if (at + 4 > d.size())
            return false;
        // Подряд идущие FF - заполнение.
        while (at < d.size() && uchar(d.at(at)) == 0xFF)
            ++at;
        if (at >= d.size())
            return false;
        const int marker = uchar(d.at(at));
        ++at;
        // Маркеры без длины: TEM, RST0..7, SOI.
        if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD8))
            continue;
        // Конец или начало данных, а кадра не было.
        if (marker == 0xD9 || marker == 0xDA)
            return false;
        if (at + 2 > d.size())
            return false;
        const int length = be16(d, at);
        if (length < 2)
            return false;
        if (isFrameMarker(marker)) {
            // длина(2), точность(1), высота(2), ширина(2)
            if (length < 7 || at + 7 > d.size())
                return false;
            *height = be16(d, at + 3);
            *width = be16(d, at + 5);
            return true;
        }
        at += length;
    }
    return false;
}

} // namespace

bool imageSize(const QByteArray &data, int *width, int *height)
{
    int w = 0;
    int h = 0;
    bool known = false;
    if (data.size() >= 4 && uchar(data.at(0)) == 0xFF && uchar(data.at(1)) == 0xD8) {
        known = jpegSize(data, &w, &h);
    } else if (data.size() >= 24 && data.startsWith("\x89PNG\r\n\x1a\n") && data.mid(12, 4) == "IHDR") {
        const qint64 pw = be32(data, 16);
        const qint64 ph = be32(data, 20);
        // Больше 2^31 - 1 PNG не бывает.
        if (pw > 0 && ph > 0 && pw <= 0x7FFFFFFF && ph <= 0x7FFFFFFF) {
            w = int(pw);
            h = int(ph);
            known = true;
        }
    } else if (data.size() >= 10 && (data.startsWith("GIF87a") || data.startsWith("GIF89a"))) {
        w = le16(data, 6);
        h = le16(data, 8);
        known = true;
    } else if (data.size() >= 26 && data.startsWith("BM")) {
        const qint64 bw = le32signed(data, 18);
        const qint64 bh = le32signed(data, 22);
        // Высота BMP отрицательная - строки сверху вниз.
        const qint64 ah = bh < 0 ? -bh : bh;
        if (bw > 0 && ah > 0 && bw <= 0x7FFFFFFF && ah <= 0x7FFFFFFF) {
            w = int(bw);
            h = int(ah);
            known = true;
        }
    }
    if (!known || w <= 0 || h <= 0)
        return false;
    if (width)
        *width = w;
    if (height)
        *height = h;
    return true;
}

DecodeBox previewBox(const QByteArray &data, int maxSide)
{
    DecodeBox box;
    int w = 0;
    int h = 0;
    if (!imageSize(data, &w, &h)) {
        // WebP проверяет заявленное сам (media/webp) - ему ширина разбора.
        if (data.size() >= 12 && data.startsWith("RIFF") && data.mid(8, 4) == "WEBP") {
            box.pixelWidth = maxSide > 0 ? maxSide : 0;
            return box;
        }
        // Остальное незнакомое не разбираем: превью WhatsApp - JPEG, а TIFF,
        // JPEG XR или ICO система разобрала бы, не спросив, сколько в них
        // заявлено.
        box.refused = true;
        return box;
    }
    box.width = w;
    box.height = h;
    if (qint64(w) * qint64(h) > qint64(kMaxPreviewPixels)) {
        box.refused = true;
        return box;
    }
    if (maxSide <= 0 || qMax(w, h) <= maxSide)
        return box;                     // как есть: не растягиваем
    if (w >= h)
        box.pixelWidth = maxSide;
    else
        box.pixelHeight = maxSide;
    return box;
}

}} // namespace wa::media
