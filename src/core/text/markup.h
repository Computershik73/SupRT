#pragma once

// Разметка текста WhatsApp: *жирный*, _курсив_, ~зачёркнутый~,
// ```моноширинный``` и `встроенный код`, плюс ссылки (Ui/MessageText.cs
// C#-приложения).
//
// WhatsApp размечает прямо в строке знаками, и знак считается разметкой,
// только если стоит на границе слова: «2*3*4» - арифметика, а не жирная
// тройка. Регулярные выражения - те же, что в C#; \s, \S - юникодные
// (UseUnicodePropertiesOption), как в .NET, а \w выписан классом .NET
// (markup.cpp): \w движка Qt (PCRE) другой.
//
// Здесь - только смысл: текст режется на отрезки с признаками, а Run,
// Hyperlink и Paragraph из них строит пузырь (app/controls/messagebubble):
// слою core WinRT недоступен. Порядок разбора - как в C#: сначала блоки
// ```…``` (внутри них ничего не размечается), потом знаки (вложенные -
// рекурсивно; внутри `…` - уже ничего), и только в простом тексте - ссылки.
//
// У ссылки два вида: что показать (как написано, без хвостовой точки или
// скобки - «см. www.ya.ru.» не тащит точку в адрес) и куда вести (www. -
// с http://). Годится ли адрес, решает app/ (Uri в C# был TryCreate): не
// годится - те же отрезки показываются простым текстом.
//
// Зачёркивания среди Inline на Windows Phone 8.1 нет, поэтому признак strike
// пузырь пока не рисует - текст остаётся обычным, но без тильд (так же в C#).

#include <QtCore/QString>
#include <QtCore/QVector>

namespace wa { namespace text {

struct Span {
    QString text;
    QString link;       // адрес ссылки; пусто - не ссылка
    bool bold;
    bool italic;
    bool strike;
    bool mono;
    // ui1: знаки, которых нет в Segoe UI Emoji телефона 8.1 - своим шрифтом
    // (text/emoji.h, withEmojiFont); spans() его не ставит.
    bool emojiFont;

    Span() : bold(false), italic(false), strike(false), mono(false), emojiFont(false) {}
};

// Отрезки текста сообщения, по порядку; пустых нет.
QVector<Span> spans(const QString &text);

// Текст без знаков разметки - для превью, цитат и уведомлений.
QString plain(const QString &text);

}} // namespace wa::text
