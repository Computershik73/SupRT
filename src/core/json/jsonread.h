#pragma once

// Терпимое чтение JSON ядра - как Core/Json.cs C#-приложения.
//
// Ядро опускает пустые поля, чтобы события были короче (docs/core-api.md),
// поэтому отсутствие ключа - обычное дело, а не ошибка: читается пустое.
// И типы прощаются: число, прочитанное строкой, даёт свой текст (как
// InvariantCulture в C#), строка, прочитанная числом, разбирается.
//
// Запросы к ядру составляются как QJsonObject и уходят compact() - в
// Qt 5.6 нет QJsonObject::value(QLatin1String), поэтому ключи - QString.

#include <QtCore/QByteArray>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonObject>
#include <QtCore/QString>

namespace wa { namespace json {

// Пустой объект / массив, если текст не разобрался.
QJsonObject parseObject(const QByteArray &text);
QJsonArray parseArray(const QByteArray &text);

QString str(const QJsonObject &o, const char *key);
qint64 num(const QJsonObject &o, const char *key);
double real(const QJsonObject &o, const char *key);
bool flag(const QJsonObject &o, const char *key);
QJsonObject obj(const QJsonObject &o, const char *key);
QJsonArray arr(const QJsonObject &o, const char *key);
// Ключ есть и не null.
bool has(const QJsonObject &o, const char *key);

QByteArray compact(const QJsonObject &o);
QByteArray compact(const QJsonArray &a);

}} // namespace wa::json
