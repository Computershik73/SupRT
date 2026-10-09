// core/text/markup: plain() - текст без знаков разметки WhatsApp, как
// MessageText.Plain C#-приложения.
//
// Ожидания - вывод самого C#-кода (те же два Regex, Regex.Replace) под .NET:
// регулярные выражения переносились дословно, а движки разные (.NET и
// PCRE2 в Qt), и расхождения в \w, \s, «.» и просмотрах назад видны только на
// краях - они здесь и собраны: знак на границе слова и внутри, вложенная
// разметка (один проход, как в C#), переводы строк, юникодные буквы рядом со
// знаком.

#include <QtTest/QtTest>

#include "text/markup.h"

using namespace wa;

class TestMarkup : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void plain_data();
    void plain();
};

void TestMarkup::plain_data()
{
    QTest::addColumn<QString>("in");
    QTest::addColumn<QString>("expected");
    QTest::newRow("bold") << "*bold*" << "bold";
    QTest::newRow("italic") << "_it_" << "it";
    QTest::newRow("strike") << "~st~" << "st";
    QTest::newRow("code") << "`code`" << "code";
    QTest::newRow("mono") << "```mono```" << "mono";
    QTest::newRow("arithmetic") << "2*3*4" << "2*3*4";
    QTest::newRow("inside sentence") << "a *b* c" << "a b c";
    QTest::newRow("a*b") << "*a*b*" << "a*b";
    QTest::newRow("a_b") << "_a_b_" << "a_b";
    QTest::newRow("a**b") << "*a**b*" << "a**b";
    QTest::newRow("nested one pass") << "*_x_*" << "_x_";
    QTest::newRow("two stars") << "**" << "**";
    QTest::newRow("spaced") << "* a *" << "* a *";
    QTest::newRow("space before close") << "*a *" << "*a *";
    QTest::newRow("glued to word") << "word*bold*" << "word*bold*";
    QTest::newRow("in parens") << "(*x*)" << "(x)";
    QTest::newRow("before dot") << "*x*." << "x.";
    QTest::newRow("mono multiline") << "```a\nb```" << "a\nb";
    QTest::newRow("mono then bold") << "```*x*```" << "x";
    QTest::newRow("snake") << "_snake_case_name_" << "snake_case_name";
    QTest::newRow("bold across lf") << "*multi\nline*" << "*multi\nline*";
    QTest::newRow("bold across crlf") << "*a\r\nb*" << "*a\r\nb*";
    QTest::newRow("bold with cr") << "*a\rb*" << "a\rb";
    QTest::newRow("cyrillic") << QStringLiteral("*а*") << QStringLiteral("а");
    QTest::newRow("cyrillic glued") << QStringLiteral("ы*а*") << QStringLiteral("ы*а*");
    QTest::newRow("cyrillic italic") << QStringLiteral("_привет_ мир") << QStringLiteral("привет мир");
    QTest::newRow("two tildes") << "~~" << "~~";
    QTest::newRow("x_y_z") << "x_y_z" << "x_y_z";
    QTest::newRow("two bolds") << "*a* *b*" << "a b";
    QTest::newRow("two codes") << "`a` and `b`" << "a and b";
    QTest::newRow("url") << "http://x.com/_a_" << "http://x.com/a";
    QTest::newRow("superscript") << (QStringLiteral("*a") + QChar(0x00B9) + QStringLiteral("*"))
                                 << (QStringLiteral("a") + QChar(0x00B9));
    QTest::newRow("digit after") << "*1*2" << "*1*2";
    QTest::newRow("accent before") << (QString(QChar(0x00E9)) + QStringLiteral("*x*"))
                                   << (QString(QChar(0x00E9)) + QStringLiteral("*x*"));
    QTest::newRow("accent after") << (QStringLiteral("*x*") + QChar(0x00E9))
                                  << (QStringLiteral("*x*") + QChar(0x00E9));
    QTest::newRow("combining after") << (QStringLiteral("_x_") + QChar(0x0301))
                                     << (QStringLiteral("_x_") + QChar(0x0301));
    // \w у .NET - L, Mn, Nd, Pc; у PCRE2 - другой (No и Nl - да, Mn - нет).
    QTest::newRow("superscript after") << (QStringLiteral("*x*") + QChar(0x00B9)) << (QStringLiteral("x") + QChar(0x00B9));
    QTest::newRow("superscript before") << (QStringLiteral("x") + QChar(0x00B9) + QStringLiteral("*y*"))
                                        << (QStringLiteral("x") + QChar(0x00B9) + QStringLiteral("y"));
    QTest::newRow("roman before") << (QString(QChar(0x2163)) + QStringLiteral("*y*"))
                                  << (QString(QChar(0x2163)) + QStringLiteral("y"));
    QTest::newRow("undertie after") << (QStringLiteral("*y*") + QChar(0x203F))
                                    << (QStringLiteral("*y*") + QChar(0x203F));
    QTest::newRow("emoji") << (QStringLiteral("*") + QChar(0xD83D) + QChar(0xDE00) + QStringLiteral("*"))
                           << (QString(QChar(0xD83D)) + QChar(0xDE00));
    QTest::newRow("zwsp before") << (QStringLiteral("a") + QChar(0x200B) + QStringLiteral("*b*"))
                                 << (QStringLiteral("a") + QChar(0x200B) + QStringLiteral("b"));
    QTest::newRow("two monos") << "```a``` ```b```" << "a b";
    QTest::newRow("six backticks") << "``````" << "````";
    QTest::newRow("mixed") << QStringLiteral("*жирный* и _курсив_ ~зачёркнутый~")
                           << QStringLiteral("жирный и курсив зачёркнутый");
    QTest::newRow("empty") << "" << "";
}

void TestMarkup::plain()
{
    QFETCH(QString, in);
    QFETCH(QString, expected);
    QCOMPARE(text::plain(in), expected);
}

QTEST_GUILESS_MAIN(TestMarkup)
#include "tst_markup.moc"
