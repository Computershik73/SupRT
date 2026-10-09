// core/json/jsonread: терпимое чтение JSON ядра - как Core/Json.cs.
//
// Ожидания взяты из C#: отсутствующий ключ - пусто/0/false, число строкой
// разбирается, строка из числа - его текст без «.0» (InvariantCulture), bool
// читается только из bool. Плюс то, что важно ядру: compact() пишет большие
// целые (мс, ts) цифрами, а не 1.7e+12 - ядро читает их как int64.

#include <QtTest/QtTest>

#include "json/jsonread.h"

using namespace wa;

class TestJson : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void parse();
    void str_data();
    void str();
    void num_data();
    void num();
    void realAndFlag();
    void objArrHas();
    void compactNumbers();
    void compactUtf8();
};

namespace {

QJsonObject sample()
{
    return json::parseObject(
        "{\"s\":\"text\",\"i\":42,\"neg\":-7,\"f\":1.5,\"big\":1700000000123,\"huge\":1e20,"
        "\"t\":true,\"no\":false,\"nul\":null,\"o\":{\"a\":1},\"arr\":[1,2,3],"
        "\"si\":\"123\",\"sp\":\" 77 \",\"sx\":\"12x\",\"sf\":\"1.5\",\"st\":\"true\",\"e\":\"\"}");
}

} // namespace

void TestJson::parse()
{
    QVERIFY(json::parseObject(QByteArray()).isEmpty());
    QVERIFY(json::parseObject("not json").isEmpty());
    QVERIFY(json::parseObject("[1,2]").isEmpty());           // массив - не объект
    QCOMPARE(json::parseObject("{\"a\":1}").size(), 1);
    QVERIFY(json::parseArray(QByteArray()).isEmpty());
    QVERIFY(json::parseArray("{\"a\":1}").isEmpty());
    QVERIFY(json::parseArray("[1,").isEmpty());
    QCOMPARE(json::parseArray("[1,2,3]").size(), 3);
    QCOMPARE(sample().size(), 17);
}

void TestJson::str_data()
{
    QTest::addColumn<QString>("key");
    QTest::addColumn<QString>("expected");
    QTest::newRow("string") << "s" << "text";
    QTest::newRow("int") << "i" << "42";
    QTest::newRow("negative") << "neg" << "-7";
    QTest::newRow("fraction") << "f" << "1.5";
    QTest::newRow("big int") << "big" << "1700000000123";
    QTest::newRow("true") << "t" << "true";
    QTest::newRow("false") << "no" << "false";
    QTest::newRow("null") << "nul" << "";
    QTest::newRow("object") << "o" << "";
    QTest::newRow("array") << "arr" << "";
    QTest::newRow("missing") << "missing" << "";
    QTest::newRow("empty") << "e" << "";
}

void TestJson::str()
{
    QFETCH(QString, key);
    QFETCH(QString, expected);
    const QByteArray k = key.toLatin1();
    QCOMPARE(json::str(sample(), k.constData()), expected);
}

void TestJson::num_data()
{
    QTest::addColumn<QString>("key");
    QTest::addColumn<qint64>("expected");
    QTest::newRow("int") << "i" << qint64(42);
    QTest::newRow("negative") << "neg" << qint64(-7);
    QTest::newRow("fraction truncates") << "f" << qint64(1);
    QTest::newRow("big") << "big" << qint64(1700000000123LL);
    QTest::newRow("string int") << "si" << qint64(123);
    QTest::newRow("string with spaces") << "sp" << qint64(77);   // long.TryParse пропускает пробелы
    QTest::newRow("string junk") << "sx" << qint64(0);
    QTest::newRow("string fraction") << "sf" << qint64(0);      // long.TryParse("1.5") - нет
    QTest::newRow("bool") << "t" << qint64(0);
    QTest::newRow("null") << "nul" << qint64(0);
    QTest::newRow("missing") << "missing" << qint64(0);
}

void TestJson::num()
{
    QFETCH(QString, key);
    QFETCH(qint64, expected);
    const QByteArray k = key.toLatin1();
    QCOMPARE(json::num(sample(), k.constData()), expected);
}

void TestJson::realAndFlag()
{
    const QJsonObject o = sample();
    QCOMPARE(json::real(o, "f"), 1.5);
    QCOMPARE(json::real(o, "i"), 42.0);
    QCOMPARE(json::real(o, "sf"), 0.0);       // строка числом не читается
    QCOMPARE(json::real(o, "missing"), 0.0);
    QVERIFY(json::flag(o, "t"));
    QVERIFY(!json::flag(o, "no"));
    QVERIFY(!json::flag(o, "st"));            // "true" строкой - не bool
    QVERIFY(!json::flag(o, "i"));
    QVERIFY(!json::flag(o, "missing"));
}

void TestJson::objArrHas()
{
    const QJsonObject o = sample();
    QCOMPARE(json::obj(o, "o").value(QStringLiteral("a")).toInt(), 1);
    QVERIFY(json::obj(o, "arr").isEmpty());
    QVERIFY(json::obj(o, "missing").isEmpty());
    QCOMPARE(json::arr(o, "arr").size(), 3);
    QVERIFY(json::arr(o, "o").isEmpty());
    QVERIFY(json::arr(o, "missing").isEmpty());
    QVERIFY(json::has(o, "e"));               // пустая строка - есть
    QVERIFY(json::has(o, "no"));
    QVERIFY(!json::has(o, "nul"));            // null - как нет
    QVERIFY(!json::has(o, "missing"));
}

void TestJson::compactNumbers()
{
    // Время в мс и ts уходят ядру double-ами QJsonValue: должны остаться
    // целыми цифрами (yyjson в ядре читает их как int64).
    QJsonObject q;
    q.insert(QStringLiteral("muteUntilMs"), double(1793000000123LL));
    q.insert(QStringLiteral("beforeTs"), double(1727280000));
    q.insert(QStringLiteral("limit"), 500);
    q.insert(QStringLiteral("never"), -1.0);
    QCOMPARE(json::compact(q),
             QByteArray("{\"beforeTs\":1727280000,\"limit\":500,\"muteUntilMs\":1793000000123,\"never\":-1}"));

    QJsonArray a;
    a.append(QStringLiteral("79001234567"));
    QCOMPARE(json::compact(a), QByteArray("[\"79001234567\"]"));
}

void TestJson::compactUtf8()
{
    // Строки - UTF-8 как есть (не \u), кавычки и переводы строк - экранированы.
    QJsonObject q;
    q.insert(QStringLiteral("text"), QStringLiteral("Привет \"мир\"\n"));
    const QByteArray out = json::compact(q);
    QCOMPARE(QString::fromUtf8(out), QStringLiteral("{\"text\":\"Привет \\\"мир\\\"\\n\"}"));
    QCOMPARE(json::str(json::parseObject(out), "text"), QStringLiteral("Привет \"мир\"\n"));
}

QTEST_GUILESS_MAIN(TestJson)
#include "tst_json.moc"
