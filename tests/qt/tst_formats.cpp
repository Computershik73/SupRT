// core/text/formats: тексты на экране - как Ui/Formats.cs, Models/ChatItem.cs
// (OneLine), Models/MessageItem.cs (TicksFor) и Ui/MessageBubble.cs
// (KindLabel, QuotePreview) C#-приложения.
//
// Откуда ожидания. Для функций без культуры (Size, Duration, Phone, Initials,
// OneLine) - из самого C#-кода, выполненного под .NET (PowerShell Add-Type,
// см. tests/qt/README.md): строки здесь - его вывод. Для дат C# брал имена из
// культуры ru-RU системы, и они у систем разные (Windows 11 даёт «Вт» и
// «5 май» для "ddd" и "d MMM"); Qt-версия держит свои таблицы - «пн», «5 мая»,
// как записано в комментарии Formats.cs («вчера», «пн», «5 мая»). Тест
// закрепляет именно их.
//
// Даты - от сегодняшнего дня по местным часам; ветки, которые в этот день
// года проверить нельзя (неделя назад - уже прошлый год), пропускаются.

#include <QtTest/QtTest>

#include "support/testutil.h"
#include "text/formats.h"
#include "text/names.h"

using namespace wa;
using testutil::localSecs;

class TestFormats : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void chatTime();
    void chatTimeMonths();
    void messageTime();
    void dayHeader();
    void lastSeen();
    void duration_data();
    void duration();
    void size_data();
    void size();
    void phone_data();
    void phone();
    void initials_data();
    void initials();
    void system_data();
    void system();
    void systemParticipantJson();
    void ticksFor();
    void kindLabel_data();
    void kindLabel();
    void quotePreview();
    void oneLine_data();
    void oneLine();
    // ui1
    void shownNumber();
    void placeholderAndStamp();
};

namespace {

const QString kIvan = QStringLiteral("79001111111@s.whatsapp.net");
const QString kPetr = QStringLiteral("79002222222@s.whatsapp.net");
const QString kStranger = QStringLiteral("79003333333@s.whatsapp.net");
const QString kMe = QStringLiteral("79000000000@s.whatsapp.net");
const QString kMeLid = QStringLiteral("100200300@lid");

// Таблицы - QStringLiteral, не узкие строки: VS2013 с BOM переводит узкие
// литералы в кодовую страницу ANSI (docs/qt-architecture.md, «Код»).
QString dayShortRu(int dayOfWeek)
{
    const QString names[] = { QString(), QStringLiteral("пн"), QStringLiteral("вт"), QStringLiteral("ср"),
                              QStringLiteral("чт"), QStringLiteral("пт"), QStringLiteral("сб"),
                              QStringLiteral("вс") };
    return names[dayOfWeek];
}

QString monthShortRu(int month)
{
    const QString names[] = { QString(), QStringLiteral("янв"), QStringLiteral("фев"), QStringLiteral("мар"),
                              QStringLiteral("апр"), QStringLiteral("мая"), QStringLiteral("июн"),
                              QStringLiteral("июл"), QStringLiteral("авг"), QStringLiteral("сен"),
                              QStringLiteral("окт"), QStringLiteral("ноя"), QStringLiteral("дек") };
    return names[month];
}

QString monthLongRu(int month)
{
    const QString names[] = { QString(), QStringLiteral("января"), QStringLiteral("февраля"),
                              QStringLiteral("марта"), QStringLiteral("апреля"), QStringLiteral("мая"),
                              QStringLiteral("июня"), QStringLiteral("июля"), QStringLiteral("августа"),
                              QStringLiteral("сентября"), QStringLiteral("октября"), QStringLiteral("ноября"),
                              QStringLiteral("декабря") };
    return names[month];
}

QString astral(uint ucs4)
{
    return QString::fromUcs4(&ucs4, 1);
}

QJsonObject extra(int stub, const QJsonArray &params)
{
    QJsonObject o;
    o.insert(QStringLiteral("stub"), stub);
    if (!params.isEmpty())
        o.insert(QStringLiteral("params"), params);
    return o;
}

QJsonArray params(const QString &a, const QString &b = QString())
{
    QJsonArray p;
    p.append(a);
    if (!b.isEmpty())
        p.append(b);
    return p;
}

} // namespace

void TestFormats::initTestCase()
{
    text::Names::remember(kIvan, QStringLiteral("Иван"));
    text::Names::remember(kPetr, QStringLiteral("Пётр"));
    text::Names::setMe(kMe, kMeLid);
}

void TestFormats::chatTime()
{
    const QDate today = QDate::currentDate();
    QCOMPARE(text::chatTime(0), QString());
    QCOMPARE(text::chatTime(-5), QString());
    QCOMPARE(text::chatTime(localSecs(today, 14, 25)), QStringLiteral("14:25"));
    QCOMPARE(text::chatTime(localSecs(today, 0, 0)), QStringLiteral("00:00"));
    QCOMPARE(text::chatTime(localSecs(today.addDays(-1), 23, 59)), QStringLiteral("вчера"));
    QCOMPARE(text::chatTime(localSecs(today.addDays(-1), 0, 1)), QStringLiteral("вчера"));
    for (int back = 2; back <= 6; ++back) {
        const QDate day = today.addDays(-back);
        QCOMPARE(text::chatTime(localSecs(day, 12, 0)), dayShortRu(day.dayOfWeek()));
    }
    // Будущее (часы телефона отстают) - тоже день недели, как в C#.
    QCOMPARE(text::chatTime(localSecs(today.addDays(3), 12, 0)), dayShortRu(today.addDays(3).dayOfWeek()));

    const QDate week = today.addDays(-7);
    const QString weekText = week.year() == today.year()
        ? QString::number(week.day()) + QLatin1Char(' ') + monthShortRu(week.month())
        : week.toString(QStringLiteral("dd.MM.yy"));
    QCOMPARE(text::chatTime(localSecs(week, 12, 0)), weekText);

    QCOMPARE(text::chatTime(localSecs(QDate(2020, 3, 5), 10, 0)), QStringLiteral("05.03.20"));
    QCOMPARE(text::chatTime(localSecs(QDate(2019, 12, 31), 23, 0)), QStringLiteral("31.12.19"));
}

void TestFormats::chatTimeMonths()
{
    // «5 мая» - месяцы этого года, что старше недели.
    const QDate today = QDate::currentDate();
    int checked = 0;
    for (int month = 1; month <= 12; ++month) {
        const QDate day(today.year(), month, 5);
        if (day > today.addDays(-7))
            break;
        QCOMPARE(text::chatTime(localSecs(day, 12, 0)), QStringLiteral("5 ") + monthShortRu(month));
        ++checked;
    }
    if (checked == 0)
        QSKIP("start of the year: no month older than a week yet");
    if (QDate(today.year(), 5, 5) <= today.addDays(-7))
        QCOMPARE(text::chatTime(localSecs(QDate(today.year(), 5, 5), 12, 0)), QStringLiteral("5 мая"));
}

void TestFormats::messageTime()
{
    const QDate today = QDate::currentDate();
    QCOMPARE(text::messageTime(0), QString());
    QCOMPARE(text::messageTime(localSecs(today, 9, 5)), QStringLiteral("09:05"));
    QCOMPARE(text::messageTime(localSecs(QDate(2020, 3, 5), 23, 59)), QStringLiteral("23:59"));
}

void TestFormats::dayHeader()
{
    const QDate today = QDate::currentDate();
    QCOMPARE(text::dayHeader(today), QStringLiteral("сегодня"));
    QCOMPARE(text::dayHeader(today.addDays(-1)), QStringLiteral("вчера"));
    for (int month = 1; month <= 12; ++month) {
        const QDate old(2020, month, 1);
        QCOMPARE(text::dayHeader(old), QStringLiteral("1 ") + monthLongRu(month) + QStringLiteral(" 2020"));
        const QDate thisYear(today.year(), month, 28);
        if (thisYear != today && thisYear != today.addDays(-1))
            QCOMPARE(text::dayHeader(thisYear), QStringLiteral("28 ") + monthLongRu(month));
    }
    if (today.year() != 2025)
        QCOMPARE(text::dayHeader(QDate(2025, 5, 5)), QStringLiteral("5 мая 2025"));
}

void TestFormats::lastSeen()
{
    const QDate today = QDate::currentDate();
    QCOMPARE(text::lastSeen(0), QStringLiteral("не в сети"));
    QCOMPARE(text::lastSeen(-1), QStringLiteral("не в сети"));
    QCOMPARE(text::lastSeen(localSecs(today, 9, 5)), QStringLiteral("был(а) в 09:05"));
    QCOMPARE(text::lastSeen(localSecs(today.addDays(-1), 21, 30)), QStringLiteral("был(а) вчера в 21:30"));
    // Старше вчера - день, месяц и время (как у WhatsApp и Sup); не этот год - и год.
    const QDate older = today.addDays(-3);
    if (older.year() == today.year()) {
        QCOMPARE(text::lastSeen(localSecs(older, 14, 5)),
                 QStringLiteral("был(а) ") + QString::number(older.day()) + QLatin1Char(' ')
                     + text::longDate(older).section(QLatin1Char(' '), 1, 1) + QStringLiteral(" в 14:05"));
    }
    QCOMPARE(text::lastSeen(localSecs(QDate(2020, 5, 5), 12, 0)), QStringLiteral("был(а) 05.05.2020 в 12:00"));
    QCOMPARE(text::lastSeen(localSecs(QDate(2020, 12, 31), 23, 59)), QStringLiteral("был(а) 31.12.2020 в 23:59"));
    const QDate thisYear(today.year(), 1, 1);
    if (thisYear < today.addDays(-1))
        QCOMPARE(text::lastSeen(localSecs(thisYear, 9, 0)), QStringLiteral("был(а) 1 января в 09:00"));
}

void TestFormats::duration_data()
{
    QTest::addColumn<qint64>("seconds");
    QTest::addColumn<QString>("expected");
    const qint64 in[] = { -5, 0, 5, 59, 60, 65, 600, 3599, 3600, 7325 };
    const char *const out[] = { "0:00", "0:00", "0:05", "0:59", "1:00", "1:05", "10:00", "59:59", "60:00", "122:05" };
    for (int i = 0; i < 10; ++i)
        QTest::newRow(out[i]) << in[i] << QString::fromLatin1(out[i]);
}

void TestFormats::duration()
{
    QFETCH(qint64, seconds);
    QFETCH(QString, expected);
    QCOMPARE(text::duration(seconds), expected);
}

void TestFormats::size_data()
{
    // Вывод C# Formats.Size под .NET (ru-RU, "0.#").
    QTest::addColumn<qint64>("bytes");
    QTest::addColumn<QString>("expected");
    QTest::newRow("0") << qint64(0) << QString();
    QTest::newRow("-1") << qint64(-1) << QString();
    QTest::newRow("1") << qint64(1) << QStringLiteral("1 Б");
    QTest::newRow("512") << qint64(512) << QStringLiteral("512 Б");
    QTest::newRow("1023") << qint64(1023) << QStringLiteral("1023 Б");
    QTest::newRow("1024") << qint64(1024) << QStringLiteral("1 КБ");
    QTest::newRow("1075") << qint64(1075) << QStringLiteral("1 КБ");
    QTest::newRow("1076") << qint64(1076) << QStringLiteral("1,1 КБ");
    QTest::newRow("1080") << qint64(1080) << QStringLiteral("1,1 КБ");
    QTest::newRow("1177") << qint64(1177) << QStringLiteral("1,1 КБ");
    QTest::newRow("1536") << qint64(1536) << QStringLiteral("1,5 КБ");
    QTest::newRow("1048575") << qint64(1048575) << QStringLiteral("1024 КБ");
    QTest::newRow("1048576") << qint64(1048576) << QStringLiteral("1 МБ");
    QTest::newRow("1310720") << qint64(1310720) << QStringLiteral("1,3 МБ");
    QTest::newRow("1415577") << qint64(1415577) << QStringLiteral("1,3 МБ");
    QTest::newRow("3355443") << qint64(3355443) << QStringLiteral("3,2 МБ");
    QTest::newRow("10485760") << qint64(10485760) << QStringLiteral("10 МБ");
    QTest::newRow("1073741824") << qint64(1073741824) << QStringLiteral("1024 МБ");
    QTest::newRow("5000000000") << qint64(5000000000LL) << QStringLiteral("4768,4 МБ");
}

void TestFormats::size()
{
    QFETCH(qint64, bytes);
    QFETCH(QString, expected);
    QCOMPARE(text::size(bytes), expected);
}

void TestFormats::phone_data()
{
    QTest::addColumn<QString>("jid");
    QTest::addColumn<QString>("expected");
    QTest::newRow("ru") << "79001234567@s.whatsapp.net" << "+7 900 123-45-67";
    QTest::newRow("device") << "79001234567:12@s.whatsapp.net" << "+7 900 123-45-67";
    QTest::newRow("lid") << "123456@lid" << "123456";
    QTest::newRow("group") << "120363@g.us" << "120363";
    QTest::newRow("de") << "4915112345678@s.whatsapp.net" << "+4915112345678";
    QTest::newRow("bare") << "79001234567" << "+7 900 123-45-67";
    QTest::newRow("ten digits") << "7900123456@s.whatsapp.net" << "+7900123456";
    QTest::newRow("eight") << "89001234567@s.whatsapp.net" << "+89001234567";
    QTest::newRow("broadcast") << "status@broadcast" << "status";
    QTest::newRow("short") << "7:1@s.whatsapp.net" << "+7";
    QTest::newRow("no user") << "@s.whatsapp.net" << "+";
    QTest::newRow("empty") << "" << "";
}

void TestFormats::phone()
{
    QFETCH(QString, jid);
    QFETCH(QString, expected);
    QCOMPARE(text::phone(jid), expected);
}

void TestFormats::initials_data()
{
    // Вывод C# Formats.Initials под .NET. «ß straße» не проверяется: .NET
    // оставляет «ß» в верхнем регистре, Qt даёт «SS» (полное сопоставление
    // регистров) - разница в одном редком знаке, см. README.
    QTest::addColumn<QString>("title");
    QTest::addColumn<QString>("expected");
    QTest::newRow("two words") << QStringLiteral("Иван Петров") << QStringLiteral("ИП");
    QTest::newRow("lower") << QStringLiteral("иван петров") << QStringLiteral("ИП");
    QTest::newRow("one word") << QStringLiteral("Иван") << QStringLiteral("И");
    QTest::newRow("digits second") << QStringLiteral("Иван 123") << QStringLiteral("И");
    QTest::newRow("phone") << QStringLiteral("+7 900") << QStringLiteral("#");
    QTest::newRow("spaces") << QStringLiteral("  Анна  Мария  ") << QStringLiteral("АМ");
    QTest::newRow("emoji first") << (astral(0x1F600) + QStringLiteral(" Smile")) << (astral(0x1F600) + QStringLiteral("S"));
    QTest::newRow("emoji second") << (QStringLiteral("Smile ") + astral(0x1F600)) << QStringLiteral("S");
    QTest::newRow("astral letter") << (QStringLiteral("a ") + astral(0x1D400) + QStringLiteral("bc"))
                                   << (QStringLiteral("A") + astral(0x1D400));
    QTest::newRow("tab only") << QStringLiteral("\t") << QStringLiteral("?");
    QTest::newRow("tab inside") << QStringLiteral("x\ty") << QStringLiteral("X");
    QTest::newRow("dz") << (QString(QChar(0x01C6)) + QStringLiteral("emal ") + QChar(0x01C6))
                        << (QString(QChar(0x01C4)) + QChar(0x01C4));
    QTest::newRow("i i") << QStringLiteral("i i") << QStringLiteral("II");
    QTest::newRow("accent") << (QString(QChar(0xE9)) + QStringLiteral(" ") + QChar(0xE9))
                            << (QString(QChar(0xC9)) + QChar(0xC9));
    QTest::newRow("combining second") << (QStringLiteral("a ") + QChar(0x0301) + QStringLiteral("b")) << QStringLiteral("A");
    QTest::newRow("blank") << QStringLiteral("  ") << QStringLiteral("?");
    QTest::newRow("empty") << QString() << QStringLiteral("?");
    QTest::newRow("plus") << QStringLiteral("+") << QStringLiteral("#");
    QTest::newRow("plus a") << QStringLiteral("+ a") << QStringLiteral("#");
    QTest::newRow("digits") << QStringLiteral("1 2") << QStringLiteral("1");
}

void TestFormats::initials()
{
    QFETCH(QString, title);
    QFETCH(QString, expected);
    QCOMPARE(text::initials(title), expected);
}

void TestFormats::system_data()
{
    QTest::addColumn<QJsonObject>("extra");
    QTest::addColumn<QString>("actor");
    QTest::addColumn<QString>("expected");

    QTest::newRow("1") << extra(1, QJsonArray()) << kIvan << QStringLiteral("Сообщение удалено");
    QTest::newRow("20") << extra(20, params(QStringLiteral("Друзья"))) << kIvan
                        << QStringLiteral("Иван создал(а) группу «Друзья»");
    QTest::newRow("21") << extra(21, params(QStringLiteral("Новое"))) << kIvan
                        << QStringLiteral("Иван сменил(а) название на «Новое»");
    QTest::newRow("21 empty") << extra(21, QJsonArray()) << kIvan
                              << QStringLiteral("Иван сменил(а) название на «»");
    QTest::newRow("22") << extra(22, QJsonArray()) << kIvan << QStringLiteral("Иван сменил(а) фото группы");
    QTest::newRow("23") << extra(23, QJsonArray()) << kIvan << QStringLiteral("Иван сбросил(а) ссылку-приглашение");
    QTest::newRow("24") << extra(24, QJsonArray()) << kIvan << QStringLiteral("Иван сменил(а) описание группы");
    QTest::newRow("25 on") << extra(25, params(QStringLiteral("on"))) << kIvan
                           << QStringLiteral("Изменять сведения группы могут только админы");
    QTest::newRow("25 off") << extra(25, params(QStringLiteral("off"))) << kIvan
                            << QStringLiteral("Изменять сведения группы могут все участники");
    QTest::newRow("26 on") << extra(26, params(QStringLiteral("on"))) << kIvan
                           << QStringLiteral("Писать в группу могут только админы");
    QTest::newRow("26 none") << extra(26, QJsonArray()) << kIvan
                             << QStringLiteral("Писать в группу могут все участники");
    QTest::newRow("27") << extra(27, params(kPetr, kStranger)) << kMe
                        << QStringLiteral("Вы добавил(а) Пётр, +7 900 333-33-33");
    QTest::newRow("27 nobody") << extra(27, QJsonArray()) << QString()
                               << QStringLiteral("Кто-то добавил(а) участника");
    QTest::newRow("28 me lid") << extra(28, params(kPetr)) << kMeLid << QStringLiteral("Вы удалил(а) Пётр");
    QTest::newRow("29") << extra(29, params(kPetr)) << kIvan << QStringLiteral("Пётр теперь админ");
    QTest::newRow("30") << extra(30, params(kPetr)) << kIvan << QStringLiteral("Пётр больше не админ");
    QTest::newRow("31") << extra(31, params(kPetr)) << QString() << QStringLiteral("Пётр присоединился(ась) по ссылке");
    QTest::newRow("32") << extra(32, params(kPetr)) << QString() << QStringLiteral("Пётр вышел(ла)");
    QTest::newRow("32 nobody") << extra(32, QJsonArray()) << QString() << QStringLiteral("участника вышел(ла)");
    QTest::newRow("33") << extra(33, params(kStranger)) << QString()
                        << QStringLiteral("+7 900 333-33-33 сменил(а) номер");
    QTest::newRow("38") << extra(38, QJsonArray()) << kIvan << QStringLiteral("Код безопасности Иван изменился");
    QTest::newRow("39") << extra(39, QJsonArray()) << QString() << QStringLiteral("Сообщения защищены сквозным шифрованием");
    QTest::newRow("40") << extra(40, QJsonArray()) << kIvan << QStringLiteral("Пропущенный звонок");
    QTest::newRow("41") << extra(41, QJsonArray()) << kIvan << QStringLiteral("Пропущенный видеозвонок");
    QTest::newRow("45") << extra(45, QJsonArray()) << kIvan << QStringLiteral("Пропущенный групповой звонок");
    QTest::newRow("46") << extra(46, QJsonArray()) << kIvan << QStringLiteral("Пропущенный групповой видеозвонок");
    QTest::newRow("69") << extra(69, QJsonArray()) << kIvan << QStringLiteral("Изменены настройки исчезающих сообщений");
    QTest::newRow("72") << extra(72, QJsonArray()) << kIvan << QStringLiteral("Изменены настройки исчезающих сообщений");
    QTest::newRow("140") << extra(140, params(kIvan)) << QString() << QStringLiteral("Иван присоединился(ась)");
    QTest::newRow("142") << extra(142, QJsonArray()) << kIvan << QStringLiteral("Иван создал(а) сообщество");
    QTest::newRow("unknown") << extra(999, QJsonArray()) << kIvan << QStringLiteral("Служебное событие (999)");
    QTest::newRow("no extra") << QJsonObject() << kIvan << QStringLiteral("Служебное событие (0)");

    QJsonObject asText;
    asText.insert(QStringLiteral("stub"), QStringLiteral("27"));    // число строкой - как Num в C#
    asText.insert(QStringLiteral("params"), params(kIvan));
    QTest::newRow("stub as text") << asText << kPetr << QStringLiteral("Пётр добавил(а) Иван");

    QJsonArray mixed;
    mixed.append(5);                                               // не строка - пропускается
    mixed.append(kIvan);
    QTest::newRow("non-string params") << extra(29, mixed) << QString() << QStringLiteral("Иван теперь админ");
}

void TestFormats::system()
{
    QFETCH(QJsonObject, extra);
    QFETCH(QString, actor);
    QFETCH(QString, expected);
    QCOMPARE(text::system(extra, actor), expected);
}

void TestFormats::systemParticipantJson()
{
    // Baileys 7: участник - JSON; имя по phoneNumber, иначе по id.
    QJsonObject withPhone;
    withPhone.insert(QStringLiteral("id"), QStringLiteral("5555@lid"));
    withPhone.insert(QStringLiteral("phoneNumber"), kPetr);
    QJsonObject idOnly;
    idOnly.insert(QStringLiteral("id"), kIvan);
    QJsonArray p;
    p.append(QString::fromUtf8(QJsonDocument(withPhone).toJson(QJsonDocument::Compact)));
    p.append(QString::fromUtf8(QJsonDocument(idOnly).toJson(QJsonDocument::Compact)));
    QCOMPARE(text::system(extra(28, p), kIvan), QStringLiteral("Иван удалил(а) Пётр, Иван"));

    // Сломанный JSON - как есть, номером.
    QCOMPARE(text::system(extra(32, params(QStringLiteral("{oops"))), QString()),
             QStringLiteral("+{oops вышел(ла)"));
}

void TestFormats::ticksFor()
{
    QCOMPARE(text::ticksFor(0), QStringLiteral("!"));
    QCOMPARE(text::ticksFor(1), QString(QChar(0x25F7)));
    QCOMPARE(text::ticksFor(2), QString(QChar(0x2713)));
    QCOMPARE(text::ticksFor(3), QString(2, QChar(0x2713)));
    QCOMPARE(text::ticksFor(4), QString(2, QChar(0x2713)));
    QCOMPARE(text::ticksFor(-1), QString(2, QChar(0x2713)));   // default в C#
}

void TestFormats::kindLabel_data()
{
    QTest::addColumn<QString>("kind");
    QTest::addColumn<QString>("expected");
    QTest::newRow("image") << "image" << QStringLiteral("Фото");
    QTest::newRow("video") << "video" << QStringLiteral("Видео");
    QTest::newRow("gif") << "gif" << QStringLiteral("GIF");
    QTest::newRow("ptv") << "ptv" << QStringLiteral("Видеосообщение");
    QTest::newRow("ptt") << "ptt" << QStringLiteral("Голосовое сообщение");
    QTest::newRow("audio") << "audio" << QStringLiteral("Аудио");
    QTest::newRow("document") << "document" << QStringLiteral("Документ");
    QTest::newRow("sticker") << "sticker" << QStringLiteral("Стикер");
    QTest::newRow("location") << "location" << QStringLiteral("Место");
    QTest::newRow("live_location") << "live_location" << QStringLiteral("Место");
    QTest::newRow("contact") << "contact" << QStringLiteral("Контакт");
    QTest::newRow("poll") << "poll" << QStringLiteral("Опрос");
    QTest::newRow("event") << "event" << QStringLiteral("Событие");
    QTest::newRow("text") << "text" << QString();
    QTest::newRow("system") << "system" << QString();
    QTest::newRow("empty") << "" << QString();
}

void TestFormats::kindLabel()
{
    QFETCH(QString, kind);
    QFETCH(QString, expected);
    QCOMPARE(text::kindLabel(kind), expected);
}

void TestFormats::quotePreview()
{
    QCOMPARE(text::quotePreview(QStringLiteral("image"), QString()), QStringLiteral("Фото"));
    QCOMPARE(text::quotePreview(QStringLiteral("image"), QStringLiteral("*подпись*")), QStringLiteral("Фото: подпись"));
    QCOMPARE(text::quotePreview(QStringLiteral("text"), QStringLiteral("_привет_ мир")), QStringLiteral("привет мир"));
    QCOMPARE(text::quotePreview(QString(), QString()), QString());
    QCOMPARE(text::quotePreview(QStringLiteral("ptt"), QString()), QStringLiteral("Голосовое сообщение"));
}

void TestFormats::oneLine_data()
{
    // Вывод C# ChatItem.OneLine под .NET.
    QTest::addColumn<QString>("in");
    QTest::addColumn<QString>("expected");
    QTest::newRow("lf") << "a\nb" << "a b";
    QTest::newRow("crlf twice") << "a\r\n\r\nb" << "a b";
    QTest::newRow("leading spaces only") << "  a" << "  a";        // одни пробелы - как есть
    QTest::newRow("leading spaces and lf") << "  a\n" << "a";
    QTest::newRow("space lf") << " \na" << "a";
    QTest::newRow("u2028") << (QStringLiteral("a") + QChar(0x2028) + QStringLiteral("b")) << "a b";
    QTest::newRow("u2029") << (QStringLiteral("a") + QChar(0x2029) + QStringLiteral("b")) << "a b";
    QTest::newRow("u0085") << (QStringLiteral("a") + QChar(0x0085) + QStringLiteral("b")) << "a b";
    QTest::newRow("nbsp") << (QStringLiteral("a") + QChar(0x00A0) + QStringLiteral("b")) << "a b";
    QTest::newRow("tab") << "a\tb" << "a b";
    QTest::newRow("trailing lf") << "a\n" << "a";
    QTest::newRow("double space") << "a  b" << "a  b";
    QTest::newRow("space lf space") << "a \n b" << "a b";
    QTest::newRow("lf only") << "\n" << "";
    QTest::newRow("zwsp") << (QStringLiteral("a") + QChar(0x200B) + QStringLiteral("b"))
                          << (QStringLiteral("a") + QChar(0x200B) + QStringLiteral("b"));
    QTest::newRow("ideographic") << (QStringLiteral("a") + QChar(0x3000) + QStringLiteral("b")) << "a b";
    QTest::newRow("ogham") << (QStringLiteral("a") + QChar(0x1680) + QStringLiteral("b")) << "a b";
    QTest::newRow("narrow nbsp") << (QStringLiteral("a") + QChar(0x202F) + QStringLiteral("b")) << "a b";
    QTest::newRow("vt") << "a\vb" << "a b";
    QTest::newRow("ff") << "a\fb" << "a b";
    QTest::newRow("unit sep") << (QStringLiteral("a") + QChar(0x001F) + QStringLiteral("b"))
                              << (QStringLiteral("a") + QChar(0x001F) + QStringLiteral("b"));
    QTest::newRow("bom") << (QStringLiteral("a") + QChar(0xFEFF) + QStringLiteral("b"))
                         << (QStringLiteral("a") + QChar(0xFEFF) + QStringLiteral("b"));
    QTest::newRow("empty") << "" << "";
    QTest::newRow("cyrillic") << QStringLiteral("Встречаемся\nв семь") << QStringLiteral("Встречаемся в семь");
}

void TestFormats::oneLine()
{
    QFETCH(QString, in);
    QFETCH(QString, expected);
    QCOMPARE(text::oneLine(in), expected);
}

// ----- ui1 -----

void TestFormats::shownNumber()
{
    // Sup ChatInfoPage.phone(): у чата LID номера нет - и цифры LID номером
    // не показываются; названия по-прежнему берут phone() запасным.
    QCOMPARE(text::shownNumber(QStringLiteral("79001234567@s.whatsapp.net")), QStringLiteral("+7 900 123-45-67"));
    QCOMPARE(text::shownNumber(QStringLiteral("123456789012345@lid")), QString());
    QCOMPARE(text::phone(QStringLiteral("123456789012345@lid")), QStringLiteral("123456789012345"));
    QCOMPARE(text::shownNumber(QString()), QString());
}

void TestFormats::placeholderAndStamp()
{
    QCOMPARE(text::placeholderText(), QStringLiteral("Откройте WhatsApp на телефоне, чтобы увидеть это сообщение"));
    QCOMPARE(text::kindLabel(QStringLiteral("placeholder")), QStringLiteral("Сообщение"));
    const QDate day(2026, 3, 12);
    QCOMPARE(text::stamp(localSecs(day, 14, 5)), QStringLiteral("12.03.2026, 14:05"));
    QCOMPARE(text::stamp(0), QString());
    // Окна правки и «удалить у всех» (Sup kEditMs, kRevokeMs).
    QCOMPARE(int(text::kEditSeconds), 15 * 60);
    QCOMPARE(int(text::kRevokeSeconds), 60 * 3600);
}

QTEST_GUILESS_MAIN(TestFormats)
#include "tst_formats.moc"
