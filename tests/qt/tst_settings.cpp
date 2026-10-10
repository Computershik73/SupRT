// core/settings: ini-файл в LocalState вместо LocalSettings C#-приложения.
//
// Что проверяется:
//   - значения по умолчанию - те же, что у Core/Settings.cs (прокси нет,
//     "http", TLS 0, фото сами, стикеры двигаются, журнал краткий, история
//     целиком, «в сети» - да);
//   - вход переноса (app/platform/settingsmigration.cpp): строки, int и bool в
//     том виде, в каком их отдают LocalSettings, переживают запись и чтение
//     заново - в том числе пароль прокси со знаками, которые QSettings в ini
//     пишет по-особому (запятая, «@» в начале, кавычки, кириллица);
//   - отметка «перенос был» ставится и читается;
//   - ini, написанный руками (строки "true"/"2080"), читается.

#include <QtTest/QtTest>

#include "settings/settings.h"

using namespace wa;

class TestSettings : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void init();
    void defaults();
    void roundTrip();
    void awkwardStrings_data();
    void awkwardStrings();
    void proxyTypeEmpty();
    void migrationInput();
    void migrationPartial();
    void handWrittenIni();
    void lists();       // ui1: недавние поиски и смайлы

private:
    QString file() const { return dir_->path() + QStringLiteral("\\settings.ini"); }
    QScopedPointer<QTemporaryDir> dir_;
};

void TestSettings::init()
{
    dir_.reset(new QTemporaryDir);
    QVERIFY(dir_->isValid());
}

void TestSettings::defaults()
{
    Settings s(file());
    QCOMPARE(s.proxyHost(), QString());
    QCOMPARE(s.proxyPort(), 0);
    QCOMPARE(s.proxyType(), QStringLiteral("http"));
    QCOMPARE(s.proxyUser(), QString());
    QCOMPARE(s.proxyPassword(), QString());
    QCOMPARE(s.tlsBackend(), 0);
    QCOMPARE(s.autoPhotos(), true);
    QCOMPARE(s.animateStickers(), true);
    QCOMPARE(s.detailedLog(), false);
    QCOMPARE(s.fullHistory(), true);
    QCOMPARE(s.showOnline(), true);
    QCOMPARE(s.migrated(), false);
}

void TestSettings::roundTrip()
{
    {
        Settings s(file());
        s.setProxyHost(QStringLiteral("10.0.0.1"));
        s.setProxyPort(2080);
        s.setProxyType(QStringLiteral("socks5"));
        s.setProxyUser(QStringLiteral("user"));
        s.setProxyPassword(QStringLiteral("secret"));
        s.setTlsBackend(2);
        s.setAutoPhotos(false);
        s.setAnimateStickers(false);
        s.setDetailedLog(true);
        s.setFullHistory(false);
        s.setShowOnline(false);
    }   // деструктор пишет на диск
    QVERIFY(QFile::exists(file()));
    Settings s(file());
    QCOMPARE(s.proxyHost(), QStringLiteral("10.0.0.1"));
    QCOMPARE(s.proxyPort(), 2080);
    QCOMPARE(s.proxyType(), QStringLiteral("socks5"));
    QCOMPARE(s.proxyUser(), QStringLiteral("user"));
    QCOMPARE(s.proxyPassword(), QStringLiteral("secret"));
    QCOMPARE(s.tlsBackend(), 2);
    QCOMPARE(s.autoPhotos(), false);
    QCOMPARE(s.animateStickers(), false);
    QCOMPARE(s.detailedLog(), true);
    QCOMPARE(s.fullHistory(), false);
    QCOMPARE(s.showOnline(), false);
}

void TestSettings::awkwardStrings_data()
{
    QTest::addColumn<QString>("value");
    QTest::newRow("comma") << "a,b";
    QTest::newRow("comma space") << "a, b";
    QTest::newRow("semicolon equals") << "k=v;x";
    QTest::newRow("quotes") << "say \"hi\"";
    QTest::newRow("at start") << "@Invalid()";
    QTest::newRow("at variant") << "@Variant(abc)";
    QTest::newRow("hash") << "#not a comment";
    QTest::newRow("backslash") << "C:\\path\\x";
    QTest::newRow("percent") << "100%";
    QTest::newRow("brackets") << "[section]";
    QTest::newRow("spaces around") << "  pad  ";
    QTest::newRow("cyrillic") << QStringLiteral("пароль Ёж");
    QTest::newRow("emoji") << (QString(QChar(0xD83D)) + QChar(0xDE00));
    QTest::newRow("empty") << "";
}

void TestSettings::awkwardStrings()
{
    QFETCH(QString, value);
    {
        Settings s(file());
        s.setProxyPassword(value);
        s.setProxyHost(value);
        s.setProxyUser(value);
        s.sync();
    }
    Settings s(file());
    QCOMPARE(s.proxyPassword(), value);
    QCOMPARE(s.proxyHost(), value);
    QCOMPARE(s.proxyUser(), value);
}

void TestSettings::proxyTypeEmpty()
{
    Settings s(file());
    s.setProxyType(QString());
    QCOMPARE(s.proxyType(), QStringLiteral("http"));
    s.setProxyType(QStringLiteral("https"));
    QCOMPARE(s.proxyType(), QStringLiteral("https"));
}

void TestSettings::migrationInput()
{
    // Как migrateLocalSettings: что нашлось в LocalSettings - со своим типом.
    {
        Settings s(file());
        QVERIFY(!s.migrated());
        s.setProxyHost(QStringLiteral("proxy.example"));
        s.setProxyPort(int(3128));
        s.setProxyType(QStringLiteral("https"));
        s.setProxyUser(QStringLiteral("иван"));
        s.setProxyPassword(QStringLiteral("p@ss:w/rd, 1"));
        s.setTlsBackend(1);
        s.setAutoPhotos(false);
        s.setAnimateStickers(true);
        s.setDetailedLog(true);
        s.setFullHistory(false);
        s.setShowOnline(false);
        s.setMigrated();
        s.sync();
    }
    Settings s(file());
    QVERIFY(s.migrated());
    QCOMPARE(s.proxyHost(), QStringLiteral("proxy.example"));
    QCOMPARE(s.proxyPort(), 3128);
    QCOMPARE(s.proxyType(), QStringLiteral("https"));
    QCOMPARE(s.proxyUser(), QStringLiteral("иван"));
    QCOMPARE(s.proxyPassword(), QStringLiteral("p@ss:w/rd, 1"));
    QCOMPARE(s.tlsBackend(), 1);
    QCOMPARE(s.autoPhotos(), false);
    QCOMPARE(s.animateStickers(), true);
    QCOMPARE(s.detailedLog(), true);
    QCOMPARE(s.fullHistory(), false);
    QCOMPARE(s.showOnline(), false);
}

void TestSettings::migrationPartial()
{
    // В LocalSettings только то, что меняли на странице настроек C#: прочее
    // остаётся по умолчанию, а отметка ставится всё равно.
    {
        Settings s(file());
        s.setProxyHost(QStringLiteral("127.0.0.1"));
        s.setProxyPort(2080);
        s.setMigrated();
    }
    Settings s(file());
    QVERIFY(s.migrated());
    QCOMPARE(s.proxyHost(), QStringLiteral("127.0.0.1"));
    QCOMPARE(s.proxyPort(), 2080);
    QCOMPARE(s.proxyType(), QStringLiteral("http"));
    QCOMPARE(s.tlsBackend(), 0);
    QCOMPARE(s.fullHistory(), true);
    QCOMPARE(s.showOnline(), true);
}

void TestSettings::handWrittenIni()
{
    QFile f(file());
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("[General]\r\nproxyHost=10.1.2.3\r\nproxyPort=8080\r\nproxyType=socks5\r\n"
            "autoPhotos=false\r\nshowOnline=true\r\nmigratedFromLocalSettings=true\r\n");
    f.close();
    Settings s(file());
    QCOMPARE(s.proxyHost(), QStringLiteral("10.1.2.3"));
    QCOMPARE(s.proxyPort(), 8080);
    QCOMPARE(s.proxyType(), QStringLiteral("socks5"));
    QCOMPARE(s.autoPhotos(), false);
    QCOMPARE(s.showOnline(), true);
    QCOMPARE(s.detailedLog(), false);
    QVERIFY(s.migrated());
}

void TestSettings::lists()
{
    // ui1: списки строк - запятые, кавычки, кириллица, смайлы, один элемент.
    const uint smile = 0x1F600;
    const QStringList history = QStringList() << QStringLiteral("встреча, завтра") << QStringLiteral("\"цитата\"")
                                              << QStringLiteral("a;b=c") << QString::fromUcs4(&smile, 1);
    {
        Settings s(file());
        QCOMPARE(s.searchHistory(), QStringList());
        QCOMPARE(s.recentEmoji(), QStringList());
        s.setSearchHistory(history);
        s.setRecentEmoji(QStringList() << QString::fromUcs4(&smile, 1));
    }
    Settings again(file());
    QCOMPARE(again.searchHistory(), history);
    QCOMPARE(again.recentEmoji(), QStringList() << QString::fromUcs4(&smile, 1));
    again.setSearchHistory(QStringList());
    QCOMPARE(again.searchHistory(), QStringList());
}

QTEST_GUILESS_MAIN(TestSettings)
#include "tst_settings.moc"
