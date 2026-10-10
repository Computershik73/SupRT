#include "pch_qt.h"
#include "text/formats.h"

#include <QtCore/QJsonArray>
#include <QtCore/QStringList>

#include "json/jsonread.h"
#include "text/markup.h"
#include "text/names.h"

namespace wa { namespace text {
namespace {

// Родительный падеж: «5 мая», «5 мая 2025». Сокращения - без точки, как
// у C# после TrimEnd('.').
QString monthShort(int month)
{
    switch (month) {
    case 1: return QStringLiteral("янв");
    case 2: return QStringLiteral("фев");
    case 3: return QStringLiteral("мар");
    case 4: return QStringLiteral("апр");
    case 5: return QStringLiteral("мая");
    case 6: return QStringLiteral("июн");
    case 7: return QStringLiteral("июл");
    case 8: return QStringLiteral("авг");
    case 9: return QStringLiteral("сен");
    case 10: return QStringLiteral("окт");
    case 11: return QStringLiteral("ноя");
    default: return QStringLiteral("дек");
    }
}

QString monthLong(int month)
{
    switch (month) {
    case 1: return QStringLiteral("января");
    case 2: return QStringLiteral("февраля");
    case 3: return QStringLiteral("марта");
    case 4: return QStringLiteral("апреля");
    case 5: return QStringLiteral("мая");
    case 6: return QStringLiteral("июня");
    case 7: return QStringLiteral("июля");
    case 8: return QStringLiteral("августа");
    case 9: return QStringLiteral("сентября");
    case 10: return QStringLiteral("октября");
    case 11: return QStringLiteral("ноября");
    default: return QStringLiteral("декабря");
    }
}

// QDate::dayOfWeek(): 1 - понедельник ... 7 - воскресенье.
QString dayShort(int dayOfWeek)
{
    switch (dayOfWeek) {
    case 1: return QStringLiteral("пн");
    case 2: return QStringLiteral("вт");
    case 3: return QStringLiteral("ср");
    case 4: return QStringLiteral("чт");
    case 5: return QStringLiteral("пт");
    case 6: return QStringLiteral("сб");
    default: return QStringLiteral("вс");
    }
}

QString hhmm(const QDateTime &t)
{
    return t.toString(QStringLiteral("HH:mm"));
}

// Первый текстовый элемент слова: суррогатная пара - целиком.
QString textElement(const QString &word)
{
    if (word.isEmpty())
        return QString();
    if (word.at(0).isSurrogate() && word.size() > 1)
        return word.left(2);
    return word.left(1);
}

bool letterAt(const QString &word, int i)
{
    if (i >= word.size())
        return false;
    const QChar c = word.at(i);
    if (c.isHighSurrogate() && i + 1 < word.size() && word.at(i + 1).isLowSurrogate())
        return QChar::isLetter(QChar::surrogateToUcs4(c, word.at(i + 1)));
    return c.isLetter();
}

// Параметры служебного сообщения бывают JID, а бывают JSON участника (Baileys 7).
QStringList participantNames(const QStringList &raw)
{
    QStringList names;
    for (int i = 0; i < raw.size(); ++i) {
        QString jid = raw[i];
        if (jid.startsWith(QLatin1Char('{'))) {
            const QJsonObject o = json::parseObject(jid.toUtf8());
            if (!o.isEmpty())
                jid = json::has(o, "phoneNumber") ? json::str(o, "phoneNumber") : json::str(o, "id");
        }
        names.append(Names::get(jid));
    }
    return names;
}

} // namespace

QDateTime fromUnix(qint64 seconds)
{
    return QDateTime::fromMSecsSinceEpoch(seconds * 1000).toLocalTime();
}

QString chatTime(qint64 seconds)
{
    if (seconds <= 0)
        return QString();
    const QDateTime t = fromUnix(seconds);
    const QDate day = t.date();
    const QDate today = QDate::currentDate();
    if (day == today)
        return hhmm(t);
    if (day == today.addDays(-1))
        return QStringLiteral("вчера");
    if (day > today.addDays(-7))
        return dayShort(day.dayOfWeek());
    if (day.year() == today.year())
        return QString::number(day.day()) + QLatin1Char(' ') + monthShort(day.month());
    return t.toString(QStringLiteral("dd.MM.yy"));
}

QString messageTime(qint64 seconds)
{
    return seconds > 0 ? hhmm(fromUnix(seconds)) : QString();
}

QString dayHeader(const QDate &day)
{
    const QDate today = QDate::currentDate();
    if (day == today)
        return QStringLiteral("сегодня");
    if (day == today.addDays(-1))
        return QStringLiteral("вчера");
    const QString text = QString::number(day.day()) + QLatin1Char(' ') + monthLong(day.month());
    if (day.year() == today.year())
        return text;
    return text + QLatin1Char(' ') + QString::number(day.year());
}

QString longDate(const QDate &day)
{
    return QString::number(day.day()) + QLatin1Char(' ') + monthLong(day.month()) + QLatin1Char(' ')
         + QString::number(day.year());
}

QString lastSeen(qint64 seconds)
{
    if (seconds <= 0)
        return QStringLiteral("не в сети");
    const QDateTime t = fromUnix(seconds);
    const QDate today = QDate::currentDate();
    if (t.date() == today)
        return QStringLiteral("был(а) в ") + hhmm(t);
    if (t.date() == today.addDays(-1))
        return QStringLiteral("был(а) вчера в ") + hhmm(t);
    // Время - всегда, как у WhatsApp (и Sup: «dd.MM.yy at hh:mm»); год - если не этот.
    if (t.date().year() == today.year())
        return QStringLiteral("был(а) ") + QString::number(t.date().day()) + QLatin1Char(' ')
             + monthLong(t.date().month()) + QStringLiteral(" в ") + hhmm(t);
    return QStringLiteral("был(а) ") + t.toString(QStringLiteral("dd.MM.yyyy")) + QStringLiteral(" в ") + hhmm(t);
}

QString duration(qint64 seconds)
{
    if (seconds < 0)
        seconds = 0;
    return QString::number(seconds / 60) + QLatin1Char(':')
         + QString::number(seconds % 60).rightJustified(2, QLatin1Char('0'));
}

QString size(qint64 bytes)
{
    if (bytes <= 0)
        return QString();
    if (bytes < 1024)
        return QString::number(bytes) + QStringLiteral(" Б");
    const bool mega = bytes >= 1024 * 1024;
    const double value = double(bytes) / (mega ? 1024.0 * 1024.0 : 1024.0);
    // "0.#" с запятой (ru-RU): одна цифра после запятой, без нуля.
    const qint64 tenths = qRound64(value * 10.0);
    QString text = QString::number(tenths / 10);
    if (tenths % 10)
        text += QLatin1Char(',') + QString::number(tenths % 10);
    return text + (mega ? QStringLiteral(" МБ") : QStringLiteral(" КБ"));
}

QString phone(const QString &jid)
{
    if (jid.isEmpty())
        return QString();
    const int at = jid.indexOf(QLatin1Char('@'));
    QString user = at >= 0 ? jid.left(at) : jid;
    const int colon = user.indexOf(QLatin1Char(':'));
    if (colon >= 0)
        user = user.left(colon);
    if (at >= 0 && !jid.endsWith(QLatin1String("@s.whatsapp.net")))
        return user;
    if (user.size() == 11 && user.at(0) == QLatin1Char('7'))
        return QStringLiteral("+7 ") + user.mid(1, 3) + QLatin1Char(' ') + user.mid(4, 3)
             + QLatin1Char('-') + user.mid(7, 2) + QLatin1Char('-') + user.mid(9, 2);
    return QLatin1Char('+') + user;
}

QString initials(const QString &title)
{
    const QString trimmed = title.trimmed();
    if (trimmed.isEmpty())
        return QStringLiteral("?");
    const QStringList words = trimmed.split(QLatin1Char(' '), QString::SkipEmptyParts);
    const QString first = textElement(words.at(0));
    if (first == QLatin1String("+"))
        return QStringLiteral("#");
    if (words.size() > 1 && letterAt(words.at(1), 0))
        return (first + textElement(words.at(1))).toUpper();
    return first.toUpper();
}

QString system(const QJsonObject &extra, const QString &actor)
{
    const int stub = int(json::num(extra, "stub"));
    QStringList p;
    const QJsonArray params = json::arr(extra, "params");
    for (int i = 0; i < params.size(); ++i) {
        if (params.at(i).isString())
            p.append(params.at(i).toString());
    }
    const QString who = actor.isEmpty() ? QStringLiteral("Кто-то") : Names::get(actor);
    const QString first = p.isEmpty() ? QString() : p.at(0);
    const QString target = p.isEmpty() ? QStringLiteral("участника")
                                       : participantNames(p).join(QStringLiteral(", "));
    const bool on = first == QLatin1String("on");

    switch (stub) {
    case 1: return QStringLiteral("Сообщение удалено");
    case 20: return who + QStringLiteral(" создал(а) группу «") + first + QStringLiteral("»");
    case 21: return who + QStringLiteral(" сменил(а) название на «") + first + QStringLiteral("»");
    case 22: return who + QStringLiteral(" сменил(а) фото группы");
    case 23: return who + QStringLiteral(" сбросил(а) ссылку-приглашение");
    case 24: return who + QStringLiteral(" сменил(а) описание группы");
    case 25: return on ? QStringLiteral("Изменять сведения группы могут только админы")
                       : QStringLiteral("Изменять сведения группы могут все участники");
    case 26: return on ? QStringLiteral("Писать в группу могут только админы")
                       : QStringLiteral("Писать в группу могут все участники");
    case 27: return who + QStringLiteral(" добавил(а) ") + target;
    case 28: return who + QStringLiteral(" удалил(а) ") + target;
    case 29: return target + QStringLiteral(" теперь админ");
    case 30: return target + QStringLiteral(" больше не админ");
    case 31: return target + QStringLiteral(" присоединился(ась) по ссылке");
    case 32: return target + QStringLiteral(" вышел(ла)");
    case 33: return target + QStringLiteral(" сменил(а) номер");
    case 38: return QStringLiteral("Код безопасности ") + who + QStringLiteral(" изменился");
    case 39: return QStringLiteral("Сообщения защищены сквозным шифрованием");
    case 40: return QStringLiteral("Пропущенный звонок");
    case 41: return QStringLiteral("Пропущенный видеозвонок");
    case 45: return QStringLiteral("Пропущенный групповой звонок");
    case 46: return QStringLiteral("Пропущенный групповой видеозвонок");
    case 72:
    case 69:
        return QStringLiteral("Изменены настройки исчезающих сообщений");
    case 140: return target + QStringLiteral(" присоединился(ась)");
    case 142: return who + QStringLiteral(" создал(а) сообщество");
    default: return QStringLiteral("Служебное событие (") + QString::number(stub) + QLatin1Char(')');
    }
}

QString ticksFor(int status)
{
    switch (status) {
    case 0: return QStringLiteral("!");
    case 1: return QString(QChar(0x25F7));              // часы: ещё не ушло
    case 2: return QString(QChar(0x2713));              // ✓
    default: return QString(2, QChar(0x2713));          // ✓✓
    }
}

QString kindLabel(const QString &kind)
{
    if (kind == QLatin1String("image")) return QStringLiteral("Фото");
    if (kind == QLatin1String("video")) return QStringLiteral("Видео");
    if (kind == QLatin1String("gif")) return QStringLiteral("GIF");
    if (kind == QLatin1String("ptv")) return QStringLiteral("Видеосообщение");
    if (kind == QLatin1String("ptt")) return QStringLiteral("Голосовое сообщение");
    if (kind == QLatin1String("audio")) return QStringLiteral("Аудио");
    if (kind == QLatin1String("document")) return QStringLiteral("Документ");
    if (kind == QLatin1String("sticker")) return QStringLiteral("Стикер");
    if (kind == QLatin1String("location") || kind == QLatin1String("live_location"))
        return QStringLiteral("Место");
    if (kind == QLatin1String("contact")) return QStringLiteral("Контакт");
    if (kind == QLatin1String("poll")) return QStringLiteral("Опрос");
    if (kind == QLatin1String("event")) return QStringLiteral("Событие");
    if (kind == QLatin1String("placeholder")) return QStringLiteral("Сообщение");     // ui1
    return QString();
}

QString quotePreview(const QString &kind, const QString &text)
{
    const QString label = kindLabel(kind);
    if (text.isEmpty())
        return label;
    return label.isEmpty() ? plain(text) : label + QStringLiteral(": ") + plain(text);
}

QString oneLine(const QString &text)
{
    if (text.isEmpty())
        return text;
    bool any = false;
    for (int i = 0; i < text.size(); ++i) {
        const QChar c = text.at(i);
        if (c != QLatin1Char(' ') && c.isSpace()) {
            any = true;
            break;
        }
    }
    if (!any)
        return text;
    QString out;
    out.reserve(text.size());
    bool space = false;
    for (int i = 0; i < text.size(); ++i) {
        const QChar c = text.at(i);
        if (c.isSpace()) {
            if (!space && !out.isEmpty())
                out += QLatin1Char(' ');
            space = true;
        } else {
            out += c;
            space = false;
        }
    }
    while (out.endsWith(QLatin1Char(' ')))
        out.chop(1);
    return out;
}

// ===== ui1 =====

QString shownNumber(const QString &jid)
{
    if (jid.endsWith(QLatin1String("@lid")))
        return QString();
    return phone(jid);
}

QString placeholderText()
{
    return QStringLiteral("Откройте WhatsApp на телефоне, чтобы увидеть это сообщение");
}

QString stamp(qint64 seconds)
{
    if (seconds <= 0)
        return QString();
    return fromUnix(seconds).toString(QStringLiteral("dd.MM.yyyy, HH:mm"));
}

QString sendFailedText(const QString &code)
{
    // "error" - отказ без кода (outbox.cpp: сбой не WhatsApp, nack без кода):
    // английское слово в скобках ничего не скажет.
    if (code.isEmpty() || code == QLatin1String("error"))
        return QStringLiteral("не отправлено");
    if (code == QLatin1String("file"))
        return QStringLiteral("не отправлено: файла больше нет");
    if (code == QLatin1String("cancelled"))
        return QStringLiteral("отправка отменена");
    return QStringLiteral("не отправлено (") + code + QLatin1Char(')');
}

QString resendFailedText(const QString &coreError)
{
    // Client::resend (native/WaCore/src/outbox.cpp).
    if (coreError.contains(QLatin1String("not in the outbox")))
        return QStringLiteral("Это сообщение уже нельзя отправить снова.");
    if (coreError.contains(QLatin1String("not a failed message")))
        return QStringLiteral("Сообщение уже отправляется.");
    return coreError;
}

// ===== /ui1 =====

}} // namespace wa::text
