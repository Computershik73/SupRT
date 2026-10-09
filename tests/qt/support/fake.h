#pragma once

// Поддельное ядро (fake/fakecore.h) языком Qt: тесту удобнее QString и
// QJsonObject, чем char * и ручной wa_free.
//
// Правило ответа ищется по подстроке аргументов вызова, а аргументы - это
// JSON запроса в том виде, в каком его составил core/wa/waclient (compact,
// ключи по алфавиту - так пишет QJsonDocument). Поэтому совпадение удобно
// задавать кусками вида "\"archived\":true" (key() ниже).

#include <QtCore/QByteArray>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QString>
#include <QtCore/QStringList>

#include "wa_core.h"
#include "fakecore.h"

namespace fake {

inline QByteArray json(const QJsonObject &o)
{
    return QJsonDocument(o).toJson(QJsonDocument::Compact);
}

inline QByteArray json(const QJsonArray &a)
{
    return QJsonDocument(a).toJson(QJsonDocument::Compact);
}

// "\"name\":value" - кусок JSON запроса для правила.
inline QString key(const char *name, const QString &value)
{
    return QLatin1Char('"') + QLatin1String(name) + QStringLiteral("\":\"") + value + QLatin1Char('"');
}

inline QString key(const char *name, bool value)
{
    return QLatin1Char('"') + QLatin1String(name) + QStringLiteral("\":")
         + (value ? QStringLiteral("true") : QStringLiteral("false"));
}

inline void reset()
{
    fake_reset();
}

inline void answer(const char *fn, const QString &match, const QByteArray &body)
{
    fake_answer(fn, match.toUtf8().constData(), body.constData());
}

inline void answer(const char *fn, const QString &match, const QJsonArray &body)
{
    answer(fn, match, json(body));
}

inline void answer(const char *fn, const QString &match, const QJsonObject &body)
{
    answer(fn, match, json(body));
}

inline void answerInt(const char *fn, const QString &match, int value)
{
    fake_answer_int(fn, match.toUtf8().constData(), value);
}

inline void fail(const char *fn, const QString &match, const QString &error)
{
    fake_fail(fn, match.toUtf8().constData(), error.toUtf8().constData());
}

inline void push(const QJsonObject &event)
{
    fake_push_event(json(event).constData());
}

inline void push(const QByteArray &event)
{
    fake_push_event(event.constData());
}

inline int count(const char *fn)
{
    return fake_call_count(fn);
}

// Аргументы каждого вызова fn, по порядку.
inline QStringList calls(const char *fn)
{
    int len = 0;
    char *buffer = fake_calls(fn, &len);
    const QString text = QString::fromUtf8(buffer, len);
    wa_free(buffer);
    QStringList lines = text.split(QLatin1Char('\n'));
    if (!lines.isEmpty() && lines.last().isEmpty())
        lines.removeLast();
    return lines;
}

inline QString lastCall(const char *fn)
{
    const QStringList all = calls(fn);
    return all.isEmpty() ? QString() : all.last();
}

inline QJsonObject lastRequest(const char *fn)
{
    return QJsonDocument::fromJson(lastCall(fn).toUtf8()).object();
}

} // namespace fake
