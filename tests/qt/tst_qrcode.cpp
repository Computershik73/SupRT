// core/media/qrcode: модули QR-кода от ядра -> картинка в точках с полями в
// четыре модуля (без полей телефон код не находит; Ui/QrImage.cs).
//
// Поддельное ядро отдаёт код 21 x 21 с узнаваемым узором (тёмный модуль, где
// x + 2y делится на 3), поэтому каждую точку картинки можно проверить.

#include <QtTest/QtTest>

#include "media/qrcode.h"
#include "support/fake.h"
#include "wa/coreapi.h"

using namespace wa;

class TestQrCode : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void pixels();
    void rejects();
};

void TestQrCode::initTestCase()
{
    QString error;
    QVERIFY2(loadCore(&error), qPrintable(error));
}

void TestQrCode::pixels()
{
    int side = -1;
    const QByteArray image = media::qrPixels(QStringLiteral("2@код,ключ"), 3, &side);
    const int border = 4;
    const int modules = 21;
    QCOMPARE(side, (modules + 2 * border) * 3);
    QCOMPARE(image.size(), side * side);
    QCOMPARE(QString::fromUtf8(fake::lastCall("wa_qr_encode").toUtf8()), QStringLiteral("2@код,ключ"));
    for (int y = 0; y < side; ++y) {
        for (int x = 0; x < side; ++x) {
            const int mx = x / 3 - border;
            const int my = y / 3 - border;
            const bool inside = mx >= 0 && mx < modules && my >= 0 && my < modules;
            const bool dark = inside && (mx + 2 * my) % 3 == 0;
            const uchar expected = dark ? 0 : 255;
            if (uchar(image.at(y * side + x)) != expected)
                QFAIL(qPrintable(QStringLiteral("pixel %1,%2").arg(x).arg(y)));
        }
    }
}

void TestQrCode::rejects()
{
    int side = -1;
    QVERIFY(media::qrPixels(QString(), 3, &side).isEmpty());
    QCOMPARE(side, 0);
    side = -1;
    QVERIFY(media::qrPixels(QStringLiteral("x"), 0, &side).isEmpty());
    QCOMPARE(side, 0);
    QVERIFY(!media::qrPixels(QStringLiteral("x"), 1, nullptr).isEmpty());
}

QTEST_GUILESS_MAIN(TestQrCode)
#include "tst_qrcode.moc"
