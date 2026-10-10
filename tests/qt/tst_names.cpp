// core/text/names: имена собеседников, известные приложению (класс Names в
// Ui/Formats.cs C#-приложения).
//
// Порядок поиска - как в C#: запомненное имя, потом «Вы» для своих jid и lid,
// потом номер. Номер вместо имени («+7 …») не запоминается - иначе он
// заслонил бы настоящее имя из контактов, пришедшее позже.

#include <QtTest/QtTest>

#include "text/names.h"

using namespace wa;

class TestNames : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void unknownIsPhone();
    void remember();
    void phoneIsNotAName();
    void me();
    void rememberedBeatsMe();
    void lidDigitsAreNotAName();    // ui1
};

void TestNames::unknownIsPhone()
{
    QCOMPARE(text::Names::get(QString()), QString());
    QCOMPARE(text::Names::get(QStringLiteral("79001234567@s.whatsapp.net")), QStringLiteral("+7 900 123-45-67"));
    QCOMPARE(text::Names::get(QStringLiteral("123@lid")), QStringLiteral("123"));
}

void TestNames::remember()
{
    const QString jid = QStringLiteral("79005550001@s.whatsapp.net");
    text::Names::remember(jid, QStringLiteral("Анна"));
    QCOMPARE(text::Names::get(jid), QStringLiteral("Анна"));
    text::Names::remember(jid, QStringLiteral("Анна Петровна"));      // новое имя заменяет
    QCOMPARE(text::Names::get(jid), QStringLiteral("Анна Петровна"));
    text::Names::remember(jid, QString());                            // пустое - не трогает
    QCOMPARE(text::Names::get(jid), QStringLiteral("Анна Петровна"));
    text::Names::remember(QString(), QStringLiteral("Никто"));
    QCOMPARE(text::Names::get(QString()), QString());
}

void TestNames::phoneIsNotAName()
{
    const QString jid = QStringLiteral("79005550002@s.whatsapp.net");
    text::Names::remember(jid, QStringLiteral("+7 900 555-00-02"));
    QCOMPARE(text::Names::get(jid), QStringLiteral("+7 900 555-00-02"));   // это phone(), не запомненное
    text::Names::remember(jid, QStringLiteral("Борис"));
    text::Names::remember(jid, QStringLiteral("+7 900 555-00-02"));
    QCOMPARE(text::Names::get(jid), QStringLiteral("Борис"));
}

void TestNames::me()
{
    text::Names::setMe(QStringLiteral("79000000000@s.whatsapp.net"), QStringLiteral("42@lid"));
    QCOMPARE(text::Names::get(QStringLiteral("79000000000@s.whatsapp.net")), QStringLiteral("Вы"));
    QCOMPARE(text::Names::get(QStringLiteral("42@lid")), QStringLiteral("Вы"));
    // Пустой lid не делает «Вы» из пустого jid.
    text::Names::setMe(QStringLiteral("79000000000@s.whatsapp.net"), QString());
    QCOMPARE(text::Names::get(QStringLiteral("42@lid")), QStringLiteral("42"));
    QCOMPARE(text::Names::get(QString()), QString());
}

void TestNames::rememberedBeatsMe()
{
    const QString jid = QStringLiteral("79000000001@s.whatsapp.net");
    text::Names::setMe(jid, QString());
    QCOMPARE(text::Names::get(jid), QStringLiteral("Вы"));
    text::Names::remember(jid, QStringLiteral("Илья"));
    QCOMPARE(text::Names::get(jid), QStringLiteral("Илья"));          // как в C#: словарь первым
}

void TestNames::lidDigitsAreNotAName()
{
    // ui1: ядро называет человека без имени цифрами его LID (Store::displayName
    // -> phoneOf) - это не имя, и номером его тоже не показать.
    const QString lid = QStringLiteral("123456789012345@lid");
    text::Names::remember(lid, QStringLiteral("123456789012345"));
    QCOMPARE(text::Names::get(lid), QStringLiteral("123456789012345"));     // phone(), а не запомненное
    text::Names::remember(lid, QStringLiteral("Вера"));
    text::Names::remember(lid, QStringLiteral("123 456-789"));
    QCOMPARE(text::Names::get(lid), QStringLiteral("Вера"));
    QVERIFY(text::Names::looksLikeNumber(QStringLiteral("+7 900")));
    QVERIFY(text::Names::looksLikeNumber(QStringLiteral("79001234567")));
    QVERIFY(!text::Names::looksLikeNumber(QStringLiteral("Вера 2")));
    QVERIFY(!text::Names::looksLikeNumber(QStringLiteral("  ")));
    QVERIFY(!text::Names::looksLikeNumber(QString()));
}

QTEST_GUILESS_MAIN(TestNames)
#include "tst_names.moc"
