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

#include "text/emoji.h"
#include "text/markup.h"

using namespace wa;

namespace {

// Знак вне BMP строкой (исходник - без многобайтовых литералов).
QString cp(uint code)
{
    return QString::fromUcs4(&code, 1);
}

} // namespace

class TestMarkup : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void plain_data();
    void plain();
    // ui1: смайлы, которых нет в Segoe UI Emoji телефона 8.1
    void needsEmojiFont_data();
    void needsEmojiFont();
    void withEmojiFont();
    void emojiGroups();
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

// ----- ui1: смайлы новее шрифта телефона (core/text/emoji) -----

void TestMarkup::needsEmojiFont_data()
{
    QTest::addColumn<uint>("code");
    QTest::addColumn<bool>("font");
    QTest::newRow("latin") << uint('A') << false;
    QTest::newRow("cyrillic") << uint(0x0416) << false;
    QTest::newRow("grinning 6.1") << uint(0x1F600) << false;
    QTest::newRow("joy 6.0") << uint(0x1F602) << false;
    QTest::newRow("thumbs up") << uint(0x1F44D) << false;
    QTest::newRow("heart bmp") << uint(0x2764) << false;
    QTest::newRow("flag letter") << uint(0x1F1F7) << false;
    QTest::newRow("rocket") << uint(0x1F680) << false;
    QTest::newRow("slight smile 7.0") << uint(0x1F642) << true;
    QTest::newRow("upside down 8.0") << uint(0x1F643) << true;
    QTest::newRow("rofl 9.0") << uint(0x1F923) << true;
    QTest::newRow("smiling hearts 11") << uint(0x1F970) << true;
    QTest::newRow("handshake") << uint(0x1F91D) << true;
    QTest::newRow("medal 7.0") << uint(0x1F3C5) << true;
    QTest::newRow("skin tone") << uint(0x1F3FD) << true;
    QTest::newRow("tag g") << uint(0xE0067) << true;
    QTest::newRow("pause 7.0") << uint(0x23F8) << true;
    QTest::newRow("orange circle 12") << uint(0x1F7E0) << true;
    QTest::newRow("vehicle 6.0 end") << uint(0x1F6C5) << false;
    QTest::newRow("vehicle 7.0") << uint(0x1F6CB) << true;
    QTest::newRow("melting 14") << uint(0x1FAE0) << true;
}

void TestMarkup::needsEmojiFont()
{
    QFETCH(uint, code);
    QFETCH(bool, font);
    QCOMPARE(text::needsEmojiFont(code), font);
}

void TestMarkup::withEmojiFont()
{
    // «Привет 😀🙂👍🏽!» - старое рисует телефон, новое и цвет кожи - Noto Emoji.
    const QString t = QStringLiteral("Привет ") + cp(0x1F600) + cp(0x1F642) + cp(0x1F44D) + cp(0x1F3FD)
                    + QStringLiteral("!");
    QVector<text::Span> out = text::withEmojiFont(text::spans(t));
    QCOMPARE(out.size(), 5);
    QCOMPARE(out.at(0).text, QStringLiteral("Привет ") + cp(0x1F600));
    QVERIFY(!out.at(0).emojiFont);
    QCOMPARE(out.at(1).text, cp(0x1F642));
    QVERIFY(out.at(1).emojiFont);
    QCOMPARE(out.at(2).text, cp(0x1F44D));
    QVERIFY(!out.at(2).emojiFont);
    QCOMPARE(out.at(3).text, cp(0x1F3FD));
    QVERIFY(out.at(3).emojiFont);
    QCOMPARE(out.at(4).text, QStringLiteral("!"));
    QVERIFY(!out.at(4).emojiFont);

    // FE0F и ZWJ сразу за таким знаком - тем же шрифтом.
    const QString seq = cp(0x1F5E8) + QChar(0xFE0F) + QChar(0x200D) + cp(0x1F600);
    out = text::withEmojiFont(text::spans(seq));
    QCOMPARE(out.size(), 2);
    QCOMPARE(out.at(0).text, cp(0x1F5E8) + QChar(0xFE0F) + QChar(0x200D));
    QVERIFY(out.at(0).emojiFont);
    QCOMPARE(out.at(1).text, cp(0x1F600));
    QVERIFY(!out.at(1).emojiFont);

    // Разметка и ссылка остаются у каждого куска.
    out = text::withEmojiFont(text::spans(QStringLiteral("*a") + cp(0x1F970) + QStringLiteral("b*")));
    QCOMPARE(out.size(), 3);
    for (int i = 0; i < out.size(); ++i)
        QVERIFY(out.at(i).bold);
    QVERIFY(out.at(1).emojiFont);

    // Без новых смайлов - те же отрезки, без деления.
    const QVector<text::Span> plain = text::spans(QStringLiteral("*жирный* и _курсив_ ") + cp(0x1F602));
    out = text::withEmojiFont(plain);
    QCOMPARE(out.size(), plain.size());
    for (int i = 0; i < out.size(); ++i)
        QVERIFY(!out.at(i).emojiFont);
}

void TestMarkup::emojiGroups()
{
    // Sup emojidata.h: восемь групп; в панели - только то, что телефон рисует сам.
    const QVector<text::EmojiGroup> &groups = text::emojiGroups();
    QCOMPARE(groups.size(), 8);
    QCOMPARE(groups.at(0).name, QStringLiteral("смайлы"));
    QCOMPARE(groups.at(7).name, QStringLiteral("символы"));
    int total = 0;
    for (int g = 0; g < groups.size(); ++g) {
        QVERIFY2(groups.at(g).emoji.size() > 20, qPrintable(groups.at(g).name));
        QCOMPARE(groups.at(g).icon, groups.at(g).emoji.first());
        for (int i = 0; i < groups.at(g).emoji.size(); ++i) {
            const QVector<uint> codes = groups.at(g).emoji.at(i).toUcs4();
            QVERIFY(!codes.isEmpty() && codes.size() <= 2);
            QVERIFY2(!text::needsEmojiFont(codes.first()), qPrintable(QString::number(codes.first(), 16)));
            if (codes.size() == 2)
                QCOMPARE(codes.at(1), uint(0xFE0F));
        }
        total += groups.at(g).emoji.size();
    }
    QVERIFY(total > 800);
    QCOMPARE(groups.at(0).emoji.first(), cp(0x1F600));
}

QTEST_GUILESS_MAIN(TestMarkup)
#include "tst_markup.moc"
