#include "pch_qt.h"
#include "media/unzip.h"

#include <QtZlib/zlib.h>

#include <cstring>

namespace wa { namespace media {
namespace {

const quint32 kEndSignature = 0x06054b50;       // конец центрального каталога
const quint32 kCentralSignature = 0x02014b50;   // запись каталога
const quint32 kLocalSignature = 0x04034b50;     // локальный заголовок
const int kEndSize = 22;
const int kCentralSize = 46;
const int kLocalSize = 30;
const int kMaxComment = 0xFFFF;
const int kChunk = 16 * 1024;

quint16 u16(const QByteArray &d, int at)
{
    const uchar *p = reinterpret_cast<const uchar *>(d.constData()) + at;
    return quint16(p[0] | (p[1] << 8));
}

quint32 u32(const QByteArray &d, int at)
{
    const uchar *p = reinterpret_cast<const uchar *>(d.constData()) + at;
    return quint32(p[0]) | (quint32(p[1]) << 8) | (quint32(p[2]) << 16) | (quint32(p[3]) << 24);
}

bool fits(const QByteArray &d, qint64 at, qint64 length)
{
    return at >= 0 && length >= 0 && at + length <= qint64(d.size());
}

void say(QString *error, const QString &text)
{
    if (error)
        *error = text;
}

// Распаковать поток zlib (windowBits: -15 - голый deflate, 31 - gzip) не
// больше limit байт.
bool inflateAll(const char *data, int length, int windowBits, int limit, QByteArray *out, QString *error)
{
    z_stream s;
    memset(&s, 0, sizeof(s));
    if (inflateInit2(&s, windowBits) != Z_OK) {
        say(error, QStringLiteral("inflateInit2"));
        return false;
    }
    s.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(data));
    s.avail_in = uInt(length);
    QByteArray result;
    int code = Z_OK;
    char chunk[kChunk];
    while (code != Z_STREAM_END) {
        s.next_out = reinterpret_cast<Bytef *>(chunk);
        s.avail_out = uInt(sizeof(chunk));
        code = inflate(&s, Z_NO_FLUSH);
        if (code != Z_OK && code != Z_STREAM_END) {
            say(error, QStringLiteral("inflate %1").arg(code));
            inflateEnd(&s);
            return false;
        }
        const int produced = int(sizeof(chunk) - s.avail_out);
        if (result.size() + produced > limit) {
            say(error, QStringLiteral("more than %1 bytes").arg(limit));
            inflateEnd(&s);
            return false;
        }
        result.append(chunk, produced);
        if (code == Z_OK && produced == 0 && s.avail_in == 0) {
            // Вход кончился раньше конца потока - обрезанный файл.
            say(error, QStringLiteral("truncated"));
            inflateEnd(&s);
            return false;
        }
    }
    inflateEnd(&s);
    *out = result;
    return true;
}

} // namespace

bool isZip(const QByteArray &data)
{
    return data.size() > 4 && data.at(0) == 'P' && data.at(1) == 'K';
}

bool isGzip(const QByteArray &data)
{
    return data.size() > 2 && uchar(data.at(0)) == 0x1F && uchar(data.at(1)) == 0x8B;
}

bool zipEntries(const QByteArray &zip, QVector<ZipEntry> *entries, QString *error)
{
    entries->clear();
    // Конец каталога - последние 22 байта плюс комментарий архива (до 64 КБ):
    // ищем подпись с конца.
    int end = -1;
    const int lowest = qMax(0, zip.size() - kEndSize - kMaxComment);
    for (int at = zip.size() - kEndSize; at >= lowest; --at) {
        if (u32(zip, at) == kEndSignature) {
            end = at;
            break;
        }
    }
    if (end < 0) {
        say(error, QStringLiteral("no end of central directory"));
        return false;
    }
    const int count = u16(zip, end + 10);
    const quint32 directorySize = u32(zip, end + 12);
    const quint32 directoryAt = u32(zip, end + 16);
    if (!fits(zip, directoryAt, directorySize)) {
        say(error, QStringLiteral("central directory out of the file"));
        return false;
    }
    qint64 at = directoryAt;
    for (int i = 0; i < count; ++i) {
        if (!fits(zip, at, kCentralSize) || u32(zip, int(at)) != kCentralSignature) {
            say(error, QStringLiteral("broken central directory"));
            return false;
        }
        const int p = int(at);
        ZipEntry e;
        const quint16 flags = u16(zip, p + 8);
        e.method = u16(zip, p + 10);
        e.packedSize = u32(zip, p + 20);
        e.size = u32(zip, p + 24);
        const int nameLength = u16(zip, p + 28);
        const int extraLength = u16(zip, p + 30);
        const int commentLength = u16(zip, p + 32);
        e.headerOffset = u32(zip, p + 42);
        if (!fits(zip, p + kCentralSize, nameLength)) {
            say(error, QStringLiteral("broken central directory"));
            return false;
        }
        const QByteArray name = zip.mid(p + kCentralSize, nameLength);
        // Бит 11 - имя в UTF-8; иначе - кодовая страница DOS, но у стикеров
        // имена латиницей, и Latin-1 их не испортит.
        e.name = (flags & 0x0800) ? QString::fromUtf8(name) : QString::fromLatin1(name);
        entries->append(e);
        at += kCentralSize + nameLength + extraLength + commentLength;
    }
    return true;
}

bool zipRead(const QByteArray &zip, const ZipEntry &entry, int limit, QByteArray *out, QString *error)
{
    out->clear();
    if (entry.size > quint32(limit)) {
        say(error, QStringLiteral("%1: %2 bytes, more than %3").arg(entry.name).arg(entry.size).arg(limit));
        return false;
    }
    const qint64 header = entry.headerOffset;
    if (!fits(zip, header, kLocalSize) || u32(zip, int(header)) != kLocalSignature) {
        say(error, QStringLiteral("%1: no local header").arg(entry.name));
        return false;
    }
    const qint64 dataAt = header + kLocalSize + u16(zip, int(header) + 26) + u16(zip, int(header) + 28);
    if (!fits(zip, dataAt, entry.packedSize)) {
        say(error, QStringLiteral("%1: data out of the file").arg(entry.name));
        return false;
    }
    const char *data = zip.constData() + dataAt;
    if (entry.method == 0) {
        if (entry.packedSize != entry.size) {
            say(error, QStringLiteral("%1: stored sizes differ").arg(entry.name));
            return false;
        }
        *out = QByteArray(data, int(entry.size));
        return true;
    }
    if (entry.method != 8) {
        say(error, QStringLiteral("%1: method %2").arg(entry.name).arg(entry.method));
        return false;
    }
    QByteArray unpacked;
    if (!inflateAll(data, int(entry.packedSize), -MAX_WBITS, limit, &unpacked, error))
        return false;
    *out = unpacked;
    return true;
}

bool gunzip(const QByteArray &data, int limit, QByteArray *out, QString *error)
{
    out->clear();
    if (!isGzip(data)) {
        say(error, QStringLiteral("not gzip"));
        return false;
    }
    // 16 + 15: только gzip, окно 32 КБ (как GZipStream).
    return inflateAll(data.constData(), data.size(), 16 + MAX_WBITS, limit, out, error);
}

}} // namespace wa::media
