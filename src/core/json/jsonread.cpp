#include "pch_qt.h"
#include "json/jsonread.h"

#include <QtCore/QJsonDocument>
#include <QtCore/QJsonValue>

#include <cmath>

namespace wa { namespace json {
namespace {

QJsonValue get(const QJsonObject &o, const char *key)
{
    return o.value(QLatin1String(key));
}

// Число текстом без хвоста «.0» у целых - как double.ToString(Invariant).
QString numberText(double d)
{
    if (d == std::floor(d) && std::fabs(d) < 1e15)
        return QString::number(qint64(d));
    return QString::number(d, 'g', 15);
}

} // namespace

QJsonObject parseObject(const QByteArray &text)
{
    if (text.isEmpty())
        return QJsonObject();
    const QJsonDocument doc = QJsonDocument::fromJson(text);
    return doc.isObject() ? doc.object() : QJsonObject();
}

QJsonArray parseArray(const QByteArray &text)
{
    if (text.isEmpty())
        return QJsonArray();
    const QJsonDocument doc = QJsonDocument::fromJson(text);
    return doc.isArray() ? doc.array() : QJsonArray();
}

QString str(const QJsonObject &o, const char *key)
{
    const QJsonValue v = get(o, key);
    switch (v.type()) {
    case QJsonValue::String: return v.toString();
    case QJsonValue::Double: return numberText(v.toDouble());
    case QJsonValue::Bool: return v.toBool() ? QStringLiteral("true") : QStringLiteral("false");
    default: return QString();
    }
}

qint64 num(const QJsonObject &o, const char *key)
{
    const QJsonValue v = get(o, key);
    if (v.isDouble())
        return qint64(v.toDouble());
    if (v.isString()) {
        bool ok = false;
        const qint64 parsed = v.toString().toLongLong(&ok);
        return ok ? parsed : 0;
    }
    return 0;
}

double real(const QJsonObject &o, const char *key)
{
    const QJsonValue v = get(o, key);
    return v.isDouble() ? v.toDouble() : 0.0;
}

bool flag(const QJsonObject &o, const char *key)
{
    const QJsonValue v = get(o, key);
    return v.isBool() && v.toBool();
}

QJsonObject obj(const QJsonObject &o, const char *key)
{
    const QJsonValue v = get(o, key);
    return v.isObject() ? v.toObject() : QJsonObject();
}

QJsonArray arr(const QJsonObject &o, const char *key)
{
    const QJsonValue v = get(o, key);
    return v.isArray() ? v.toArray() : QJsonArray();
}

bool has(const QJsonObject &o, const char *key)
{
    const QJsonValue v = get(o, key);
    return !v.isUndefined() && !v.isNull();
}

QByteArray compact(const QJsonObject &o)
{
    return QJsonDocument(o).toJson(QJsonDocument::Compact);
}

QByteArray compact(const QJsonArray &a)
{
    return QJsonDocument(a).toJson(QJsonDocument::Compact);
}

}} // namespace wa::json
