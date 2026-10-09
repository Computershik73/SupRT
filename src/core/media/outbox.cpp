#include "pch_qt.h"
#include "media/outbox.h"

#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QUuid>

namespace wa { namespace media {

QString outboxFolder(const QString &localFolder)
{
    return QDir::toNativeSeparators(localFolder + QStringLiteral("/wa/outbox"));
}

QString outboxName(const QString &extension)
{
    // Guid.NewGuid().ToString("N").Substring(0, 12) в C#: цифры GUID без
    // скобок и чёрточек, строчными.
    QString digits = QUuid::createUuid().toString();
    digits.remove(QLatin1Char('{')).remove(QLatin1Char('}')).remove(QLatin1Char('-'));
    return digits.left(kOutboxNameDigits).toLower() + extension.toLower();
}

QString outboxSibling(const QString &path, const QString &extension)
{
    const QString folder = QFileInfo(path).path();
    return QDir::toNativeSeparators(folder + QLatin1Char('/') + outboxName(extension));
}

}} // namespace wa::media
