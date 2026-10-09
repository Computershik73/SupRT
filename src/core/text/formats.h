#pragma once

// Как числа, даты и служебные события выглядят на экране - по-русски, как в
// «Сообщениях» самой Windows Phone: «вчера», «пн», «5 мая». Перенос
// Ui/Formats.cs C#-приложения целиком, плюс то, что там было разбросано по
// моделям и пузырям: галочки статуса (MessageItem.TicksFor), подписи видов
// вложений и превью цитаты (MessageBubble.KindLabel / QuotePreview),
// превью одной строкой (ChatItem.OneLine).
//
// Названия месяцев и дней - свои, а не из QLocale: у Qt на телефоне нет
// русских данных ICU, а у C# они шли из системы, и «5 мая» должно остаться
// «5 мая» на обеих системах.
//
// Время - местное (как ToLocalTime() в C#). Всё, что зависит от «сейчас»
// («вчера», «был(а) в…»), считается в момент вызова.

#include <QtCore/QDate>
#include <QtCore/QDateTime>
#include <QtCore/QJsonObject>
#include <QtCore/QString>

namespace wa { namespace text {

QDateTime fromUnix(qint64 seconds);

// Время в списке чатов: сегодня - часы, вчера - «вчера», неделя - день.
QString chatTime(qint64 seconds);
// «12:30».
QString messageTime(qint64 seconds);
// Разделитель дней в переписке: «сегодня», «вчера», «5 мая», «5 мая 2025».
QString dayHeader(const QDate &day);
// Дата полностью, всегда с годом: «5 мая 2025» (C# "d MMMM yyyy").
QString longDate(const QDate &day);
// «был(а) в 12:30», «был(а) вчера в 12:30», «был(а) 5 мая».
QString lastSeen(qint64 seconds);
// «1:05».
QString duration(qint64 seconds);
// «512 Б», «1,5 КБ», «3,2 МБ».
QString size(qint64 bytes);
// «79001234567@s.whatsapp.net» -> «+7 900 123-45-67».
QString phone(const QString &jid);
// Первые буквы имени - для кружка без аватарки.
QString initials(const QString &title);

// Текст служебного сообщения («Иван добавил(а) Петра»). extra -
// {"stub", "params": [...]}, actor - jid того, кто это сделал.
QString system(const QJsonObject &extra, const QString &actor);

// Галочки своего сообщения по статусу ядра (0 - ошибка ... 4 - прочитано).
QString ticksFor(int status);
// «Фото», «Голосовое сообщение» ... - или пусто для текста.
QString kindLabel(const QString &kind);
// Цитата одной строкой: «Фото: подпись».
QString quotePreview(const QString &kind, const QString &text);
// Превью одной строкой: любой пробельный знак (и U+2028/2029/0085 из
// текстов iOS и офисных программ) - один пробел.
QString oneLine(const QString &text);

}} // namespace wa::text
