#pragma once

// Имена собеседников, известные приложению: из списка чатов, контактов и
// составов групп (Ui/Formats.cs, класс Names в C#). Нужны там, где у ядра
// спрашивать поздно - в строке, которую составляют прямо сейчас: «Иван
// печатает…», «Иван добавил(а) Петра».
//
// Только поток окна: заполняют модели, читают они же и форматирование.

#include <QtCore/QString>

namespace wa { namespace text {

class Names
{
public:
    // Номер вместо имени («+7 …») не запоминается: это не имя.
    static void remember(const QString &jid, const QString &name);
    // Имя; «Вы» - для своих jid и lid; иначе номер (text::phone).
    static QString get(const QString &jid);
    // Своя учётная запись (событие "me").
    static void setMe(const QString &jid, const QString &lid);
};

}} // namespace wa::text
