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
    void lidDigitsAreNotAName();
    void digitNamesAreNames();
   // ui1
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
    text::Names::remember(lid, QStringLiteral("123 456-789 012 345"));      // те же цифры, с пробелами
    QCOMPARE(text::Names::get(lid), QStringLiteral("Вера"));
    const QString pn = QStringLiteral("79001234567@s.whatsapp.net");
    QVERIFY(text::Names::looksLikeNumber(QStringLiteral("+7 900"), pn));
    QVERIFY(text::Names::looksLikeNumber(QStringLiteral("79001234567"), pn));
    QVERIFY(text::Names::looksLikeNumber(QStringLiteral("79001234567"), QStringLiteral("79001234567:12@s.whatsapp.net")));
    QVERIFY(!text::Names::looksLikeNumber(QStringLiteral("Вера 2"), pn));
    QVERIFY(!text::Names::looksLikeNumber(QStringLiteral("  "), pn));
    QVERIFY(!text::Names::looksLikeNumber(QString(), pn));
}

void TestNames::digitNamesAreNames()
{
    // Одни цифры - ещё не цифры LID: контакт «112», группа «2024» - имена
    // (ревью ui1). Не имя - только цифры самого jid.
    const QString contact = QStringLiteral("79005550112@s.whatsapp.net");
    text::Names::remember(contact, QStringLiteral("112"));
    QCOMPARE(text::Names::get(contact), QStringLiteral("112"));
    const QString group = QStringLiteral("120363000000002024@g.us");
    text::Names::remember(group, QStringLiteral("2024"));
    QCOMPARE(text::Names::get(group), QStringLiteral("2024"));
    text::Names::remember(group, QStringLiteral("120363000000002024"));    // id группы цифрами - не имя
    QCOMPARE(text::Names::get(group), QStringLiteral("2024"));
    const QString lid = QStringLiteral("98765432101234@lid");
    text::Names::remember(lid, QStringLiteral("1414"));
    QCOMPARE(text::Names::get(lid), QStringLiteral("1414"));
    QVERIFY(!text::Names::looksLikeNumber(QStringLiteral("112"), contact));
    QVERIFY(text::Names::looksLikeNumber(QStringLiteral("98765432101234"), lid));
}

QTEST_GUILESS_MAIN(TestNames)
#include "tst_names.moc"
