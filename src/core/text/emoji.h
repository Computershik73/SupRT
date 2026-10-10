#pragma once

// Смайлы: какие из них телефон 8.1 нарисует сам, а для каких нужен свой
// шрифт, и смайлы панели по группам (перенос из Sup: emojidata.h, EmojiGrid,
// подстановка Noto Emoji в main.cpp).
//
// Segoe UI Emoji Windows Phone 8.1 знает смайлы Unicode 6.0/6.1 (их и
// показывала панель C#-приложения, проверенная на телефоне); всё, что
// добавлено позже (Unicode 7 и новее: U+1F642, U+1F923, U+1F970, U+1F91D…),
// телефон рисовал квадратиками, а модификаторы цвета кожи - квадратиком
// после смайла. Как
// у Sup: такие знаки рисует свой шрифт - Noto Emoji (одноцветный, SIL OFL
// 1.1, тот же файл, что у Sup: цвета кожи, рамка кнопки и теги в нём -
// пустые знаки нулевой ширины). Здесь - только решение «какой знак чьим
// шрифтом» (needsEmojiFont) и нарезка отрезков текста по нему
// (withEmojiFont); шрифт ставит пузырь (app/controls/messagebubble) и
// только в сборке для телефона: на Windows 10 Segoe UI Emoji свежий.
// ui3: весь остальной текст (список чатов, шапка, цитаты, имена, поиск,
// сведения, поля ввода) получает Noto Emoji не нарезкой, а списком запасных
// шрифтов в словаре телефона (app/themes/PhoneTheme.xaml,
// app/platform/emojifont) - как подстановка шрифта у Sup.
//
// Таблица «что есть у телефона» - не снятая с самого шрифта (файла
// Segoe UI Emoji 8.1 на этом ПК нет), а по версиям Unicode: всё, что
// старше 6.1 в блоках смайлов, - своим шрифтом. Ошибка в ней стоит
// одноцветного смайла вместо цветного, а не квадратика.
//
// Панель смайлов - группы Sup (emoji-test 15.1, одиночные знаки), но
// только те, что телефон рисует сам (needsEmojiFont - нет): в сетке панели
// шрифт свой не ставится. Плюс «недавние» - их держит ChatSession
// (настройки, последние kRecentEmoji).

#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QVector>

#include "text/markup.h"

namespace wa { namespace text {

enum { kRecentEmoji = 24 };

// Знак телефон 8.1 своим Segoe UI Emoji не нарисует - нужен Noto Emoji.
bool needsEmojiFont(uint code);
// Те же отрезки, но знаки needsEmojiFont - отдельными отрезками с emojiFont
// (вариант FE0F и соединитель ZWJ сразу за таким знаком - вместе с ним).
QVector<Span> withEmojiFont(const QVector<Span> &spans);

struct EmojiGroup {
    QString name;       // «смайлы», «люди» …
    QString icon;       // знак вкладки (первый в группе, как groupIcons у Sup)
    QStringList emoji;
};

// Группы панели, по порядку (без «недавних»).
const QVector<EmojiGroup> &emojiGroups();

}} // namespace wa::text
