// core/media/unzip и выбор описания Lottie (core/media/stickeranim:
// lottieJson, pickLottieEntry) - то, что в C# делали ZipArchive, GZipStream и
// LottieAnimation.FromZip.
//
// Архивы собираются здесь же своим маленьким писателем zip (deflate - zlib
// из QtCore, та же, которой читает приложение): так проверяются и записи с
// дескриптором данных (размеры только в каталоге), и комментарий архива, и
// «лгущие» размеры. Один архив - настоящий, от zipfile Python (как .was
// WhatsApp: animation/animation.json рядом с другими json).

#include <QtTest/QtTest>

#include <QtZlib/zlib.h>

#include <cstring>

#include "log/log.h"
#include "media/stickeranim.h"
#include "media/unzip.h"

using namespace wa::media;

namespace {

// .was от zipfile Python: animation/animation_secondary.json (13 байт),
// animation/animation.json (609 байт), animation/metadata.txt - deflate.
const char kPythonWas[] =
    "UEsDBBQAAAAIAMmRSV3v3wi7DwAAAA0AAAAiAAAAYW5pbWF0aW9uL2FuaW1hdGlvbl9zZWNvbmRhcnkuanNvbqtWKlOyUjLVM9UzUqoF"
    "AFBLAwQUAAAACADJkUldgeAJSeEAAABhAgAAGAAAAGFuaW1hdGlvbi9hbmltYXRpb24uanNvbnWQy46DMAxF/+WurcoBOgv/SsWCKdCi"
    "vpgkalWh/PvICXQGShXldW5iX3vAHYLtZrvJQGgtJGdC10OYcOvT9QH5KgjHtF0vEHgQ6rqOzyrnGu8gu5Jwrp6N1fPwkrtrDTEE/4RM"
    "390PCM5GvkjmfLx+X+J2cpABN12qBCCGORDsjCnpZ2SXZ5RnxGUghf8VJk7czblhpnGWQeVj1TepGDWPg8Xo/wBC5/8Uu58UfZLqXdhZ"
    "T1kwFZEvywk0hm7PU+gWhP3CsVZCRgN86JF5BfJqbd3Ue38+d2fN7Fr2UMbxC1BLAwQUAAAACADJkUldNRTy1wYAAAAEAAAAFgAAAGFu"
    "aW1hdGlvbi9tZXRhZGF0YS50eHTLTS1JBABQSwECFAAUAAAACADJkUld798Iuw8AAAANAAAAIgAAAAAAAAAAAAAAgAEAAAAAYW5pbWF0"
    "aW9uL2FuaW1hdGlvbl9zZWNvbmRhcnkuanNvblBLAQIUABQAAAAIAMmRSV2B4AlJ4QAAAGECAAAYAAAAAAAAAAAAAACAAU8AAABhbmlt"
    "YXRpb24vYW5pbWF0aW9uLmpzb25QSwECFAAUAAAACADJkUldNRTy1wYAAAAEAAAAFgAAAAAAAAAAAAAAgAFmAQAAYW5pbWF0aW9uL21l"
    "dGFkYXRhLnR4dFBLBQYAAAAAAwADANoAAACgAQAAAAA=";

void le16(QByteArray *out, quint32 v)
{
    out->append(char(v & 0xFF));
    out->append(char((v >> 8) & 0xFF));
}

void le32(QByteArray *out, quint32 v)
{
    le16(out, v & 0xFFFF);
    le16(out, v >> 16);
}

QByteArray deflateRaw(const QByteArray &data, int windowBits)
{
    z_stream s;
    memset(&s, 0, sizeof(s));
    if (deflateInit2(&s, Z_BEST_COMPRESSION, Z_DEFLATED, windowBits, 8, Z_DEFAULT_STRATEGY) != Z_OK)
        return QByteArray();
    QByteArray out(int(deflateBound(&s, uLong(data.size()))) + 64, '\0');
    s.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(data.constData()));
    s.avail_in = uInt(data.size());
    s.next_out = reinterpret_cast<Bytef *>(out.data());
    s.avail_out = uInt(out.size());
    const int code = deflate(&s, Z_FINISH);
    const int written = int(s.total_out);
    deflateEnd(&s);
    if (code != Z_STREAM_END)
        return QByteArray();
    out.resize(written);
    return out;
}

QByteArray gzipOf(const QByteArray &data)
{
    return deflateRaw(data, 16 + MAX_WBITS);
}

struct Item {
    QByteArray name;
    QByteArray data;
    quint16 method;         // 0, 8 или «не тот» (12)
    bool descriptor;        // бит 3: размеры только в каталоге
    bool utf8;
    qint64 claimedSize;     // >= 0 - соврать о распакованном размере в каталоге

    Item(const QByteArray &n, const QByteArray &d, quint16 m = 8)
        : name(n), data(d), method(m), descriptor(false), utf8(false), claimedSize(-1) {}
};

QByteArray makeZip(const QList<Item> &items, const QByteArray &comment = QByteArray())
{
    QByteArray zip;
    QByteArray central;
    for (int i = 0; i < items.size(); ++i) {
        const Item &it = items.at(i);
        const QByteArray packed = it.method == 8 ? deflateRaw(it.data, -MAX_WBITS) : it.data;
        const quint32 crc = quint32(crc32(0, reinterpret_cast<const Bytef *>(it.data.constData()),
                                          uInt(it.data.size())));
        const quint16 flags = quint16((it.descriptor ? 0x0008 : 0) | (it.utf8 ? 0x0800 : 0));
        const quint32 size = it.claimedSize >= 0 ? quint32(it.claimedSize) : quint32(it.data.size());
        const quint32 offset = quint32(zip.size());
        le32(&zip, 0x04034b50);
        le16(&zip, 20);
        le16(&zip, flags);
        le16(&zip, it.method);
        le16(&zip, 0);
        le16(&zip, 0);
        le32(&zip, it.descriptor ? 0 : crc);
        le32(&zip, it.descriptor ? 0 : quint32(packed.size()));
        le32(&zip, it.descriptor ? 0 : size);
        le16(&zip, quint32(it.name.size()));
        le16(&zip, 0);
        zip.append(it.name);
        zip.append(packed);
        if (it.descriptor) {
            le32(&zip, 0x08074b50);
            le32(&zip, crc);
            le32(&zip, quint32(packed.size()));
            le32(&zip, size);
        }
        le32(&central, 0x02014b50);
        le16(&central, 20);
        le16(&central, 20);
        le16(&central, flags);
        le16(&central, it.method);
        le16(&central, 0);
        le16(&central, 0);
        le32(&central, crc);
        le32(&central, quint32(packed.size()));
        le32(&central, size);
        le16(&central, quint32(it.name.size()));
        le16(&central, 0);
        le16(&central, 0);
        le16(&central, 0);
        le16(&central, 0);
        le32(&central, 0);
        le32(&central, offset);
        central.append(it.name);
    }
    const quint32 centralAt = quint32(zip.size());
    zip.append(central);
    le32(&zip, 0x06054b50);
    le16(&zip, 0);
    le16(&zip, 0);
    le16(&zip, quint32(items.size()));
    le16(&zip, quint32(items.size()));
    le32(&zip, quint32(central.size()));
    le32(&zip, centralAt);
    le16(&zip, quint32(comment.size()));
    zip.append(comment);
    return zip;
}

QByteArray bigText(int bytes)
{
    QByteArray text;
    text.reserve(bytes);
    for (int i = 0; text.size() < bytes; ++i)
        text.append(QByteArray::number(i)).append(',');
    text.resize(bytes);
    return text;
}

ZipEntry entry(const QString &name, quint32 size)
{
    ZipEntry e;
    e.name = name;
    e.size = size;
    return e;
}

} // namespace

class TestUnzip : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void storedAndDeflated();
    void utf8Names();
    void dataDescriptor();
    void archiveComment();
    void declaredSizeOverLimit();
    void inflatedOverLimit();
    void unsupportedMethod();
    void brokenArchives();
    void gunzipWorks();
    void gunzipLimitsAndErrors();
    void pythonArchive();
    void pickEntry();
    void lottieJsonFromFiles();

private:
    QTemporaryDir dir_;
};

void TestUnzip::initTestCase()
{
    wa::Log::open(dir_.path(), QStringLiteral("0.0.0.1"));
}

void TestUnzip::storedAndDeflated()
{
    const QByteArray text = bigText(20000);
    QList<Item> items;
    items << Item("a.txt", "hello", 0) << Item("dir/b.json", text, 8) << Item("empty", QByteArray(), 0);
    const QByteArray zip = makeZip(items);
    QVERIFY(isZip(zip));
    QVERIFY(!isGzip(zip));

    QVector<ZipEntry> entries;
    QString error;
    QVERIFY2(zipEntries(zip, &entries, &error), qPrintable(error));
    QCOMPARE(entries.size(), 3);
    QCOMPARE(entries.at(0).name, QStringLiteral("a.txt"));
    QCOMPARE(entries.at(0).method, quint16(0));
    QCOMPARE(entries.at(1).name, QStringLiteral("dir/b.json"));
    QCOMPARE(entries.at(1).method, quint16(8));
    QCOMPARE(entries.at(1).size, quint32(20000));
    QVERIFY(entries.at(1).packedSize < 20000);

    QByteArray out;
    QVERIFY2(zipRead(zip, entries.at(0), 1000, &out, &error), qPrintable(error));
    QCOMPARE(out, QByteArray("hello"));
    QVERIFY2(zipRead(zip, entries.at(1), 4 * 1024 * 1024, &out, &error), qPrintable(error));
    QCOMPARE(out, text);
    QVERIFY2(zipRead(zip, entries.at(2), 10, &out, &error), qPrintable(error));
    QVERIFY(out.isEmpty());
}

void TestUnzip::utf8Names()
{
    const QString name = QStringLiteral("стикер/анимация.json");
    Item utf(name.toUtf8(), "{}", 8);
    utf.utf8 = true;
    Item latin("caf\xe9.json", "{}", 0);       // без бита 11 - как записано (Latin-1)
    QList<Item> items;
    items << utf << latin;
    QVector<ZipEntry> entries;
    QVERIFY(zipEntries(makeZip(items), &entries, nullptr));
    QCOMPARE(entries.at(0).name, name);
    QCOMPARE(entries.at(1).name, QString(QStringLiteral("caf") + QChar(0xE9) + QStringLiteral(".json")));
}

void TestUnzip::dataDescriptor()
{
    // Размеры у таких записей - только в каталоге (локальный заголовок - нули).
    Item described("animation/animation.json", bigText(3000), 8);
    described.descriptor = true;
    Item after("next.txt", "after", 0);
    after.descriptor = true;
    QList<Item> items;
    items << described << after;
    const QByteArray zip = makeZip(items);
    QVector<ZipEntry> entries;
    QVERIFY(zipEntries(zip, &entries, nullptr));
    QByteArray out;
    QString error;
    QVERIFY2(zipRead(zip, entries.at(0), 10000, &out, &error), qPrintable(error));
    QCOMPARE(out, bigText(3000));
    QVERIFY2(zipRead(zip, entries.at(1), 10000, &out, &error), qPrintable(error));
    QCOMPARE(out, QByteArray("after"));
}

void TestUnzip::archiveComment()
{
    QList<Item> items;
    items << Item("x.json", "{\"v\":1}", 8);
    const QByteArray zip = makeZip(items, QByteArray(3000, 'c'));
    QVector<ZipEntry> entries;
    QVERIFY(zipEntries(zip, &entries, nullptr));
    QCOMPARE(entries.size(), 1);
    QByteArray out;
    QVERIFY(zipRead(zip, entries.at(0), 100, &out, nullptr));
    QCOMPARE(out, QByteArray("{\"v\":1}"));
}

void TestUnzip::declaredSizeOverLimit()
{
    QList<Item> items;
    items << Item("big.json", bigText(5000), 8);
    const QByteArray zip = makeZip(items);
    QVector<ZipEntry> entries;
    QVERIFY(zipEntries(zip, &entries, nullptr));
    QByteArray out("old");
    QString error;
    QVERIFY(!zipRead(zip, entries.at(0), 4999, &out, &error));
    QVERIFY(out.isEmpty());
    QVERIFY(error.contains(QStringLiteral("more than 4999")));
    QVERIFY(zipRead(zip, entries.at(0), 5000, &out, &error));
}

void TestUnzip::inflatedOverLimit()
{
    // Каталог врёт (10 байт), а распаковывается 50 000: предел держится и по ходу.
    Item liar("liar.json", bigText(50000), 8);
    liar.claimedSize = 10;
    QList<Item> items;
    items << liar;
    const QByteArray zip = makeZip(items);
    QVector<ZipEntry> entries;
    QVERIFY(zipEntries(zip, &entries, nullptr));
    QCOMPARE(entries.at(0).size, quint32(10));
    QByteArray out;
    QString error;
    QVERIFY(!zipRead(zip, entries.at(0), 1000, &out, &error));
    QVERIFY(error.contains(QStringLiteral("more than 1000")));
}

void TestUnzip::unsupportedMethod()
{
    QList<Item> items;
    items << Item("bz.json", "xxxx", 12);
    const QByteArray zip = makeZip(items);
    QVector<ZipEntry> entries;
    QVERIFY(zipEntries(zip, &entries, nullptr));
    QByteArray out;
    QString error;
    QVERIFY(!zipRead(zip, entries.at(0), 100, &out, &error));
    QVERIFY(error.contains(QStringLiteral("method 12")));
}

void TestUnzip::brokenArchives()
{
    QVector<ZipEntry> entries;
    QString error;
    QVERIFY(!zipEntries(QByteArray("PK not really a zip at all"), &entries, &error));
    QVERIFY(error.contains(QStringLiteral("no end of central directory")));
    QVERIFY(!zipEntries(QByteArray(), &entries, &error));

    QList<Item> items;
    items << Item("a.json", bigText(2000), 8) << Item("b.json", "{}", 0);
    const QByteArray zip = makeZip(items);

    // Каталог за концом файла.
    QByteArray shifted = zip;
    const int end = shifted.lastIndexOf(QByteArray("PK\x05\x06", 4));
    QVERIFY(end > 0);
    shifted[end + 16] = char(0xF0);
    shifted[end + 17] = char(0xFF);
    QVERIFY(!zipEntries(shifted, &entries, &error));

    // Данные записи обрезаны: каталог цел, а данных нет.
    QVERIFY(zipEntries(zip, &entries, nullptr));
    ZipEntry far = entries.at(0);
    far.headerOffset = quint32(zip.size() - 10);
    QByteArray out;
    QVERIFY(!zipRead(zip, far, 100000, &out, &error));

    // Испорченный deflate.
    ZipEntry broken = entries.at(0);
    QByteArray spoiled = zip;
    for (int i = 40; i < 60; ++i)
        spoiled[i] = char(0xFF);
    QVERIFY(!zipRead(spoiled, broken, 100000, &out, &error));
}

void TestUnzip::gunzipWorks()
{
    const QByteArray text = bigText(100000);
    const QByteArray packed = gzipOf(text);
    QVERIFY(isGzip(packed));
    QVERIFY(!isZip(packed));
    QByteArray out;
    QString error;
    QVERIFY2(gunzip(packed, 4 * 1024 * 1024, &out, &error), qPrintable(error));
    QCOMPARE(out, text);
}

void TestUnzip::gunzipLimitsAndErrors()
{
    const QByteArray packed = gzipOf(bigText(100000));
    QByteArray out("old");
    QString error;
    QVERIFY(!gunzip(packed, 99999, &out, &error));
    QVERIFY(out.isEmpty());
    QVERIFY(error.contains(QStringLiteral("more than 99999")));
    QVERIFY(gunzip(packed, 100000, &out, &error));
    // Обрезанный файл, не gzip, голый deflate без заголовка gzip.
    QVERIFY(!gunzip(packed.left(packed.size() / 2), 1000000, &out, &error));
    QVERIFY(!gunzip(QByteArray("{\"v\":1}"), 1000, &out, &error));
    QVERIFY(!gunzip(deflateRaw("abc", -MAX_WBITS), 1000, &out, &error));
}

void TestUnzip::pythonArchive()
{
    const QByteArray zip = QByteArray::fromBase64(kPythonWas);
    QVERIFY(isZip(zip));
    QVector<ZipEntry> entries;
    QString error;
    QVERIFY2(zipEntries(zip, &entries, &error), qPrintable(error));
    QCOMPARE(entries.size(), 3);
    QCOMPARE(entries.at(0).name, QStringLiteral("animation/animation_secondary.json"));
    QCOMPARE(entries.at(1).name, QStringLiteral("animation/animation.json"));
    QCOMPARE(entries.at(2).name, QStringLiteral("animation/metadata.txt"));
    QCOMPARE(pickLottieEntry(entries), 1);
    QByteArray json;
    QVERIFY2(zipRead(zip, entries.at(1), LottieFrames::kMaxJson, &json, &error), qPrintable(error));
    QCOMPARE(json.size(), 609);
    QVERIFY(json.startsWith("{\"v\":\"5.5.2\",\"fr\":30"));
    QByteArray secondary;
    QVERIFY(zipRead(zip, entries.at(0), 100, &secondary, &error));
    QCOMPARE(secondary, QByteArray("{\"v\":\"5.5.2\"}"));
}

void TestUnzip::pickEntry()
{
    QVector<ZipEntry> e;
    QCOMPARE(pickLottieEntry(e), -1);
    e << entry(QStringLiteral("readme.txt"), 100) << entry(QStringLiteral("animation/"), 0);
    QCOMPARE(pickLottieEntry(e), -1);
    // Самый большой .json, регистр не важен.
    e << entry(QStringLiteral("a.json"), 10) << entry(QStringLiteral("B.JSON"), 30) << entry(QStringLiteral("c.json"), 20);
    QCOMPARE(pickLottieEntry(e), 3);
    // При равенстве - первый по порядку (OrderBy в C# устойчив).
    e << entry(QStringLiteral("d.json"), 30);
    QCOMPARE(pickLottieEntry(e), 3);
    // animation.json главнее размера, где бы ни лежал (регистр не важен).
    e << entry(QStringLiteral("animation/Animation.JSON"), 5);
    QCOMPARE(pickLottieEntry(e), 6);
    e << entry(QStringLiteral("x/animation.json"), 7);
    QCOMPARE(pickLottieEntry(e), 7);
    // Среди animation.json - самый большой.
    e << entry(QStringLiteral("y/animation.json"), 50);
    QCOMPARE(pickLottieEntry(e), 8);
}

void TestUnzip::lottieJsonFromFiles()
{
    const QByteArray scene("{\"v\":\"5.5.2\",\"fr\":60}");
    QString error;
    // Голый json - как есть.
    QCOMPARE(lottieJson(scene, &error), scene);
    // .tgs - gzip.
    QCOMPARE(lottieJson(gzipOf(scene), &error), scene);
    // .was - zip; внутри может лежать и сжатое (как в MAX).
    QList<Item> items;
    items << Item("animation/animation.json", scene, 8) << Item("other.json", bigText(900), 8);
    QCOMPARE(lottieJson(makeZip(items), &error), scene);
    QList<Item> nested;
    nested << Item("animation/animation.json", gzipOf(scene), 0);
    QCOMPARE(lottieJson(makeZip(nested), &error), scene);
    // Python .was - то же описание, что и отдельно.
    QCOMPARE(lottieJson(QByteArray::fromBase64(kPythonWas), &error).size(), 609);

    // Ошибки - с причиной для журнала.
    QList<Item> none;
    none << Item("readme.txt", "x", 0);
    QVERIFY(lottieJson(makeZip(none), &error).isEmpty());
    QCOMPARE(error, QStringLiteral("в архиве .was нет описания"));
    QVERIFY(lottieJson(QByteArray("PK garbage garbage"), &error).isEmpty());
    QVERIFY(error.startsWith(QStringLiteral("архив .was не открылся — ")));
    QVERIFY(lottieJson(gzipOf(scene).left(10), &error).isEmpty());
    QVERIFY(error.startsWith(QStringLiteral("описание не распаковалось — ")));
    QList<Item> huge;
    huge << Item("animation/animation.json", bigText(LottieFrames::kMaxJson + 1), 8);
    QVERIFY(lottieJson(makeZip(huge), &error).isEmpty());
    QVERIFY(error.contains(QStringLiteral("more than 4194304")));
    QVERIFY(lottieJson(gzipOf(bigText(LottieFrames::kMaxJson + 1)), &error).isEmpty());
}

QTEST_GUILESS_MAIN(TestUnzip)
#include "tst_unzip.moc"
