// core/media/imagesize: размер картинки по заголовку (JPEG, PNG, GIF, BMP)
// и как разбирать превью из сообщения (ImageLoader::fromBytes): маленькое -
// как есть (не растягивать до пузыря), большое - в предел по большей
// стороне, невозможное (крошечный файл, заявивший 65535×65535) - не
// разбирать вовсе, незнакомое - как раньше, шириной предела.
//
// Заголовки собраны руками: так видно каждый байт, который читается, а
// данных за ним нет вовсе - размер из них и есть всё, чем опасно превью.

#include <QtTest/QtTest>

#include "media/imagesize.h"

using namespace wa::media;

namespace {

void be16(QByteArray *out, int v)
{
    out->append(char((v >> 8) & 0xFF));
    out->append(char(v & 0xFF));
}

void be32(QByteArray *out, quint32 v)
{
    be16(out, int(v >> 16));
    be16(out, int(v & 0xFFFF));
}

void le16(QByteArray *out, int v)
{
    out->append(char(v & 0xFF));
    out->append(char((v >> 8) & 0xFF));
}

void le32(QByteArray *out, quint32 v)
{
    le16(out, int(v & 0xFFFF));
    le16(out, int(v >> 16));
}

QByteArray segment(int marker, const QByteArray &payload)
{
    QByteArray s;
    s.append(char(0xFF));
    s.append(char(marker));
    be16(&s, payload.size() + 2);
    s.append(payload);
    return s;
}

// SOI, APP0 (JFIF), DQT, SOFn с размером, DHT, SOS.
QByteArray jpeg(int width, int height, int sof = 0xC0, bool fill = false)
{
    QByteArray j;
    j.append(char(0xFF));
    j.append(char(0xD8));
    j.append(segment(0xE0, QByteArray("JFIF\0\x01\x01\0\0\x01\0\x01\0\0", 14)));
    j.append(segment(0xDB, QByteArray(65, char(1))));
    if (fill)
        j.append(QByteArray(3, char(0xFF)));        // заполнение перед маркером
    QByteArray frame;
    frame.append(char(8));
    be16(&frame, height);
    be16(&frame, width);
    frame.append(char(3));
    frame.append(QByteArray(9, char(0x11)));
    j.append(segment(sof, frame));
    j.append(segment(0xC4, QByteArray(20, char(0))));
    j.append(segment(0xDA, QByteArray(10, char(0))));
    j.append(QByteArray(30, char(0x55)));
    j.append(char(0xFF));
    j.append(char(0xD9));
    return j;
}

QByteArray png(quint32 width, quint32 height)
{
    QByteArray p("\x89PNG\r\n\x1a\n", 8);
    be32(&p, 13);
    p.append("IHDR");
    be32(&p, width);
    be32(&p, height);
    p.append(QByteArray(5 + 4, char(0)));
    return p;
}

QByteArray gif(int width, int height)
{
    QByteArray g("GIF89a");
    le16(&g, width);
    le16(&g, height);
    g.append(QByteArray(3, char(0)));
    return g;
}

QByteArray bmp(qint32 width, qint32 height)
{
    QByteArray b("BM");
    b.append(QByteArray(16, char(0)));
    le32(&b, quint32(width));
    le32(&b, quint32(height));
    b.append(QByteArray(8, char(0)));
    return b;
}

} // namespace

class TestImageSize : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void sizes_data();
    void sizes();
    void unknown();
    void previewBox_data();
    void previewBox();
};

void TestImageSize::sizes_data()
{
    QTest::addColumn<QByteArray>("data");
    QTest::addColumn<int>("width");
    QTest::addColumn<int>("height");
    QTest::newRow("jpeg baseline") << jpeg(96, 72) << 96 << 72;
    QTest::newRow("jpeg progressive") << jpeg(64, 100, 0xC2) << 64 << 100;
    QTest::newRow("jpeg fill bytes") << jpeg(320, 240, 0xC0, true) << 320 << 240;
    QTest::newRow("jpeg huge") << jpeg(65535, 65535) << 65535 << 65535;
    QTest::newRow("png") << png(48, 32) << 48 << 32;
    QTest::newRow("png huge") << png(100000, 100000) << 100000 << 100000;
    QTest::newRow("gif") << gif(200, 150) << 200 << 150;
    QTest::newRow("bmp") << bmp(40, 30) << 40 << 30;
    QTest::newRow("bmp top-down") << bmp(40, -30) << 40 << 30;
}

void TestImageSize::sizes()
{
    QFETCH(QByteArray, data);
    QFETCH(int, width);
    QFETCH(int, height);
    int w = -1;
    int h = -1;
    QVERIFY(imageSize(data, &w, &h));
    QCOMPARE(w, width);
    QCOMPARE(h, height);
}

void TestImageSize::unknown()
{
    int w = 7;
    int h = 7;
    QVERIFY(!imageSize(QByteArray(), &w, &h));
    QVERIFY(!imageSize(QByteArray("not an image"), &w, &h));
    QVERIFY(!imageSize(jpeg(96, 72).left(40), &w, &h));        // до кадра не дошло
    QVERIFY(!imageSize(jpeg(0, 72), &w, &h));                   // нулевая сторона
    QVERIFY(!imageSize(png(0, 5), &w, &h));
    QVERIFY(!imageSize(png(0x80000000u, 5), &w, &h));
    QVERIFY(!imageSize(png(40, 30).left(20), &w, &h));
    QVERIFY(!imageSize(gif(0, 0), &w, &h));
    QVERIFY(!imageSize(bmp(-4, 4), &w, &h));
    // Только SOI и сразу данные - кадра нет.
    QByteArray noFrame;
    noFrame.append(char(0xFF));
    noFrame.append(char(0xD8));
    noFrame.append(segment(0xDA, QByteArray(4, char(0))));
    QVERIFY(!imageSize(noFrame, &w, &h));
    // Длина сегмента меньше двух - испорчен.
    QByteArray bad;
    bad.append(char(0xFF));
    bad.append(char(0xD8));
    bad.append(char(0xFF));
    bad.append(char(0xE0));
    bad.append(char(0));
    bad.append(char(1));
    bad.append(QByteArray(10, char(0)));
    QVERIFY(!imageSize(bad, &w, &h));
    QCOMPARE(w, 7);                                             // не тронуты
    QCOMPARE(h, 7);
}

void TestImageSize::previewBox_data()
{
    QTest::addColumn<QByteArray>("data");
    QTest::addColumn<int>("maxSide");
    QTest::addColumn<bool>("refused");
    QTest::addColumn<int>("pixelWidth");
    QTest::addColumn<int>("pixelHeight");
    // Настоящее превью - как есть, без растяжения до пузыря.
    QTest::newRow("small jpeg") << jpeg(96, 72) << 450 << false << 0 << 0;
    QTest::newRow("exactly the limit") << jpeg(450, 300) << 450 << false << 0 << 0;
    // Крупнее - в предел по большей стороне.
    QTest::newRow("wide") << jpeg(1600, 900) << 450 << false << 450 << 0;
    QTest::newRow("tall") << png(300, 2000) << 450 << false << 0 << 450;
    QTest::newRow("square") << gif(800, 800) << 450 << false << 450 << 0;
    // Невозможное - не разбирать.
    QTest::newRow("huge jpeg") << jpeg(65535, 65535) << 450 << true << 0 << 0;
    QTest::newRow("huge png") << png(5000, 4000) << 450 << true << 0 << 0;
    QTest::newRow("huge without limit") << jpeg(20000, 20000) << 0 << true << 0 << 0;
    QTest::newRow("at the pixel limit") << png(4096, 4096) << 450 << false << 450 << 0;
    // Незнакомое не разбираем (TIFF, JPEG XR, испорченный JPEG)...
    QTest::newRow("unknown") << QByteArray("????????????") << 450 << true << 0 << 0;
    QTest::newRow("unknown no limit") << QByteArray("????????????") << 0 << true << 0 << 0;
    QTest::newRow("tiff") << QByteArray("II*\0\x08\0\0\0\0\0\0\0", 12) << 450 << true << 0 << 0;
    // Мусор перед сегментом libjpeg пропускает - и проверка тоже, иначе
    // огромный кадр прошёл бы мимо неё.
    QByteArray stray = jpeg(65535, 65535);
    stray.insert(2, char(0x00));
    QTest::newRow("huge jpeg with a stray byte") << stray << 450 << true << 0 << 0;
    QByteArray straySmall = jpeg(96, 72);
    straySmall.insert(2, char(0x00));
    QTest::newRow("small jpeg with a stray byte") << straySmall << 450 << false << 0 << 0;
    // ...кроме WebP: его разбор проверяет заявленное сам, ему - предел.
    QTest::newRow("webp") << QByteArray("RIFF\x10\0\0\0WEBPVP8 ", 16) << 450 << false << 450 << 0;
    QTest::newRow("no limit") << jpeg(1600, 900) << 0 << false << 0 << 0;
}

void TestImageSize::previewBox()
{
    QFETCH(QByteArray, data);
    QFETCH(int, maxSide);
    QFETCH(bool, refused);
    QFETCH(int, pixelWidth);
    QFETCH(int, pixelHeight);
    const DecodeBox box = wa::media::previewBox(data, maxSide);
    QCOMPARE(box.refused, refused);
    QCOMPARE(box.pixelWidth, pixelWidth);
    QCOMPARE(box.pixelHeight, pixelHeight);
}

QTEST_GUILESS_MAIN(TestImageSize)
#include "tst_imagesize.moc"
