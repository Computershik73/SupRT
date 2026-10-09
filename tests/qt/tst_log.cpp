// core/log: формат строк и файла - как Core/Log.cs C#-приложения (журнал
// продолжается в том же LocalState\whatsapp.log после обновления), смена
// поколений на 512 КБ, отбор в выпускной сборке, запись с нескольких потоков.
//
// Журнал - одно состояние на процесс, поэтому проверки идут по порядку и
// опираются друг на друга: open() один раз в initTestCase, как в App.

#include <QtTest/QtTest>

#include <QtCore/QRegularExpression>
#include <QtCore/QThread>

#include "log/log.h"

using namespace wa;

class TestLog : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void header();
    void lineFormat();
    void emptyArea();
    void fail();
    void fileIsUtf8Crlf();
    void releaseFilter();
    void recentLimit();
    void threads();
    void qtMessages();
    void flushReopens();
    void rotation();
    void readFallsBackToOld();
    void clear();

private:
    QString logPath() const { return dir_.path() + QStringLiteral("/whatsapp.log"); }
    QString oldPath() const { return dir_.path() + QStringLiteral("/whatsapp.old.log"); }
    QByteArray fileBytes(const QString &path) const;
    QStringList fileLines() const;

    QTemporaryDir dir_;
};

namespace {

// «чч:мм:сс.ммм [область] текст»
const QRegularExpression kLine(QStringLiteral("^\\d\\d:\\d\\d:\\d\\d\\.\\d\\d\\d \\[([^\\]]+)\\] (.*)$"));

class Writer : public QThread
{
public:
    Writer(int id, int count) : id_(id), count_(count) {}

protected:
    void run() override
    {
        for (int i = 0; i < count_; ++i)
            Log::write(QStringLiteral("thr"), QStringLiteral("w%1 #%2").arg(id_).arg(i));
    }

private:
    int id_;
    int count_;
};

} // namespace

QByteArray TestLog::fileBytes(const QString &path) const
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return QByteArray();
    return f.readAll();
}

QStringList TestLog::fileLines() const
{
    QStringList lines = QString::fromUtf8(fileBytes(logPath())).split(QStringLiteral("\r\n"));
    if (!lines.isEmpty() && lines.last().isEmpty())
        lines.removeLast();
    return lines;
}

void TestLog::initTestCase()
{
    QVERIFY(dir_.isValid());
    // Папка - как LocalFolder->Path: с обратными косыми, без косой в конце.
    Log::open(QDir::toNativeSeparators(dir_.path()), QStringLiteral("0.2.0.7"));
    Log::setDetailed(true);
    QVERIFY(Log::writesEverything());
    QCOMPARE(Log::recent(), QStringLiteral("Пока пусто."));
}

void TestLog::header()
{
    Log::write(QStringLiteral("app"), QStringLiteral("первая строка"));
    const QStringList lines = fileLines();
    QCOMPARE(lines.size(), 2);
    // Заголовок запуска: дата начала работы и версия пакета.
    const QRegularExpression header(QStringLiteral(
        "^\\d\\d:\\d\\d:\\d\\d\\.\\d\\d\\d \\[app\\] ──── запуск \\d{4}-\\d\\d-\\d\\d \\d\\d:\\d\\d:\\d\\d, сборка 0\\.2\\.0\\.7 ────$"));
    QVERIFY2(header.match(lines.at(0)).hasMatch(), qPrintable(lines.at(0)));
    QVERIFY(lines.at(1).endsWith(QStringLiteral(" [app] первая строка")));
    // Время - от начала работы, а не часы дня.
    QVERIFY2(lines.at(1).startsWith(QStringLiteral("00:00:")), qPrintable(lines.at(1)));
    // Второй раз заголовок не пишется.
    Log::write(QStringLiteral("app"), QStringLiteral("вторая"));
    QCOMPARE(fileLines().size(), 3);
}

void TestLog::lineFormat()
{
    Log::write(QStringLiteral("net"), QStringLiteral("соединение: waiting (428) cannot resolve"));
    const QString last = fileLines().last();
    const QRegularExpressionMatch m = kLine.match(last);
    QVERIFY2(m.hasMatch(), qPrintable(last));
    QCOMPARE(m.captured(1), QStringLiteral("net"));
    QCOMPARE(m.captured(2), QStringLiteral("соединение: waiting (428) cannot resolve"));
    QVERIFY(Log::recent().endsWith(last));
}

void TestLog::emptyArea()
{
    Log::write(QString(), QStringLiteral("без области"));
    QVERIFY(fileLines().last().endsWith(QStringLiteral(" [?] без области")));
}

void TestLog::fail()
{
    Log::fail(QStringLiteral("chat"), QStringLiteral("список чатов"), QStringLiteral("not connected"));
    QVERIFY(fileLines().last().endsWith(QStringLiteral(" [chat] ОШИБКА список чатов — not connected")));
    Log::fail(QStringLiteral("chat"), QStringLiteral("архив"), QString());
    QVERIFY(fileLines().last().endsWith(QStringLiteral(" [chat] ОШИБКА архив")));
}

void TestLog::fileIsUtf8Crlf()
{
    const QByteArray bytes = fileBytes(logPath());
    QVERIFY(!bytes.startsWith("\xEF\xBB\xBF"));          // без BOM, как AppendLinesAsync
    QVERIFY(bytes.endsWith("\r\n"));
    QCOMPARE(bytes.count('\n'), bytes.count("\r\n"));     // только CRLF
    QVERIFY(bytes.contains(QStringLiteral("первая строка").toUtf8()));
}

void TestLog::releaseFilter()
{
#if defined(_DEBUG)
    // Отладочная сборка пишет всё всегда.
    Log::setDetailed(false);
    QVERIFY(Log::writesEverything());
    Log::setDetailed(true);
    QSKIP("the release build alone filters");
#else
    Log::setDetailed(false);
    QVERIFY(!Log::writesEverything());
    const int before = fileLines().size();
    Log::write(QStringLiteral("net"), QStringLiteral("скрытая строка"));
    Log::write(QStringLiteral("chat"), QStringLiteral("переписка"));
    QCOMPARE(fileLines().size(), before);
    QVERIFY(!Log::recent().contains(QStringLiteral("скрытая строка")));
    // Падения - всегда.
    Log::write(QStringLiteral("crash"), QStringLiteral("падение"));
    QCOMPARE(fileLines().size(), before + 1);
    QVERIFY(fileLines().last().endsWith(QStringLiteral(" [crash] падение")));
    Log::setDetailed(true);
    QVERIFY(Log::writesEverything());
#endif
}

void TestLog::recentLimit()
{
    for (int i = 0; i < 450; ++i)
        Log::write(QStringLiteral("app"), QStringLiteral("строка %1").arg(i));
    const QStringList recent = Log::recent().split(QStringLiteral("\r\n"));
    QCOMPARE(recent.size(), 400);
    QVERIFY(recent.first().endsWith(QStringLiteral("строка 50")));
    QVERIFY(recent.last().endsWith(QStringLiteral("строка 449")));
}

void TestLog::threads()
{
    const int before = fileLines().size();
    QList<Writer *> writers;
    for (int i = 0; i < 4; ++i)
        writers.append(new Writer(i, 300));
    for (int i = 0; i < writers.size(); ++i)
        writers[i]->start();
    for (int i = 0; i < writers.size(); ++i) {
        QVERIFY(writers[i]->wait(30000));
        delete writers[i];
    }
    const QStringList lines = fileLines();
    QCOMPARE(lines.size(), before + 1200);
    QSet<QString> seen;
    for (int i = before; i < lines.size(); ++i) {
        const QRegularExpressionMatch m = kLine.match(lines.at(i));
        QVERIFY2(m.hasMatch(), qPrintable(lines.at(i)));     // строки не перемешаны
        QCOMPARE(m.captured(1), QStringLiteral("thr"));
        seen.insert(m.captured(2));
    }
    QCOMPARE(seen.size(), 1200);
}

void TestLog::qtMessages()
{
    Log::captureQtMessages();
    QTest::ignoreMessage(QtWarningMsg, "warning from the test 5");
    qWarning("warning from the test %d", 5);
    QVERIFY(fileLines().last().endsWith(QStringLiteral(" [qt] warning warning from the test 5")));
}

void TestLog::flushReopens()
{
    Log::flush();   // файл закрыт (перед сном приложения)
    Log::write(QStringLiteral("app"), QStringLiteral("после сна"));
    QVERIFY(fileLines().last().endsWith(QStringLiteral(" [app] после сна")));
}

void TestLog::rotation()
{
    QVERIFY(!QFile::exists(oldPath()));
    const QString filler = QString(200, QLatin1Char('x'));
    int written = 0;
    while (QFileInfo(logPath()).size() < 512 * 1024) {
        Log::write(QStringLiteral("fill"), filler);
        QVERIFY(++written < 10000);
    }
    QVERIFY(!QFile::exists(oldPath()));
    // Следующая запись видит 512 КБ: старое уезжает в .old, новая строка - в пустой файл.
    Log::write(QStringLiteral("app"), QStringLiteral("после смены поколения"));
    QVERIFY(QFile::exists(oldPath()));
    QVERIFY(QFileInfo(oldPath()).size() >= 512 * 1024);
    const QStringList lines = fileLines();
    QCOMPARE(lines.size(), 1);
    QVERIFY(lines.first().endsWith(QStringLiteral(" [app] после смены поколения")));
    QVERIFY(Log::read().endsWith(QStringLiteral("после смены поколения\r\n")));
}

void TestLog::readFallsBackToOld()
{
    // Свежий файл пуст - read() отдаёт прошлое поколение.
    {
        QFile f(logPath());
        Log::flush();
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    }
    const QString text = Log::read();
    const QString header = QStringLiteral("──── запуск");     // вне QVERIFY: его текст - узкая строка
    QVERIFY(text.contains(header));
    QVERIFY(text.size() > 500 * 1024);
}

void TestLog::clear()
{
    Log::write(QStringLiteral("app"), QStringLiteral("перед очисткой"));
    Log::clear();
    QCOMPARE(Log::recent(), QStringLiteral("Пока пусто."));
    QCOMPARE(QFileInfo(logPath()).size(), qint64(0));
    Log::write(QStringLiteral("app"), QStringLiteral("после очистки"));
    const QStringList lines = fileLines();
    QCOMPARE(lines.size(), 1);      // заголовок запуска не повторяется (как в C#)
    QVERIFY(lines.first().startsWith(QStringLiteral("00:00:")));   // отсчёт - заново
}

QTEST_GUILESS_MAIN(TestLog)
#include "tst_log.moc"
