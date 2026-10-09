#pragma once

// Общее для тестов: чаты в JSON ядра (docs/core-api.md, «Чат») и местное
// время для проверок форматов.
//
// Чат собирается так, как его пишет ядро: пустые поля опущены. Поэтому
// построитель кладёт ключ, только когда его задали, - и модели проверяются
// на том же «терпимом» JSON, что приходит на самом деле.
//
// Время - местное, потому что форматы (core/text/formats) показывают
// местное: «сегодня в 14:25» должно быть сегодня в 14:25 на часах того, кто
// запускает тест, в любом поясе.

#include <QtCore/QDate>
#include <QtCore/QDateTime>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonObject>
#include <QtCore/QString>
#include <QtCore/QTime>

namespace testutil {

// Секунды Unix для местных даты и времени.
inline qint64 localSecs(const QDate &day, int hour, int minute)
{
    return QDateTime(day, QTime(hour, minute)).toMSecsSinceEpoch() / 1000;
}

class Chat
{
public:
    Chat(const QString &jid, const QString &title, qint64 ts)
    {
        o_.insert(QStringLiteral("jid"), jid);
        if (!title.isEmpty())
            o_.insert(QStringLiteral("title"), title);
        if (ts != 0)
            o_.insert(QStringLiteral("ts"), double(ts));
    }

    Chat &group() { o_.insert(QStringLiteral("group"), true); return *this; }
    Chat &unread(int n) { o_.insert(QStringLiteral("unread"), n); return *this; }
    Chat &pinned() { o_.insert(QStringLiteral("pinned"), true); return *this; }
    Chat &archived() { o_.insert(QStringLiteral("archived"), true); return *this; }
    Chat &mutedUntil(qint64 ms) { o_.insert(QStringLiteral("mutedUntil"), double(ms)); return *this; }
    Chat &preview(const QString &text) { o_.insert(QStringLiteral("preview"), text); return *this; }
    Chat &kind(const QString &k) { o_.insert(QStringLiteral("lastKind"), k); return *this; }
    Chat &sender(const QString &name) { o_.insert(QStringLiteral("lastSender"), name); return *this; }
    Chat &fromMe(int status)
    {
        o_.insert(QStringLiteral("lastFromMe"), true);
        o_.insert(QStringLiteral("lastStatus"), status);
        return *this;
    }
    Chat &readOnly() { o_.insert(QStringLiteral("readOnly"), true); return *this; }
    Chat &lastId(const QString &id) { o_.insert(QStringLiteral("lastId"), id); return *this; }

    QJsonObject json() const { return o_; }
    operator QJsonObject() const { return o_; }

private:
    QJsonObject o_;
};

inline QJsonObject event(const QString &type)
{
    QJsonObject e;
    e.insert(QStringLiteral("type"), type);
    return e;
}

inline QJsonObject chatEvent(const QJsonObject &chat)
{
    QJsonObject e = event(QStringLiteral("chat"));
    e.insert(QStringLiteral("chat"), chat);
    return e;
}

inline QJsonObject stateEvent(const QString &state, int reason, const QString &error)
{
    QJsonObject e = event(QStringLiteral("state"));
    e.insert(QStringLiteral("state"), state);
    if (reason != 0)
        e.insert(QStringLiteral("reason"), reason);
    if (!error.isEmpty())
        e.insert(QStringLiteral("error"), error);
    return e;
}

} // namespace testutil
