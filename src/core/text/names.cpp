#include "pch_qt.h"
#include "text/names.h"

#include <QtCore/QHash>

#include "text/formats.h"

namespace wa { namespace text {
namespace {

QHash<QString, QString> g_names;
QString g_meJid;
QString g_meLid;

} // namespace

void Names::remember(const QString &jid, const QString &name)
{
    if (jid.isEmpty() || name.isEmpty())
        return;
    if (looksLikeNumber(name, jid))
        return;     // номер (или цифры LID), а не имя
    g_names.insert(jid, name);
}

bool Names::looksLikeNumber(const QString &name, const QString &jid)
{
    if (name.startsWith(QLatin1Char('+')))
        return true;
    // ui1: цифры самого jid (и, может быть, пробелы и дефисы между ними) -
    // так ядро называет человека без имени (у LID - цифрами LID). Просто
    // цифры - не повод: контакт «112», группа «2024» - имена.
    const int at = jid.indexOf(QLatin1Char('@'));
    QString user = at >= 0 ? jid.left(at) : jid;
    const int device = user.indexOf(QLatin1Char(':'));
    if (device >= 0)
        user.truncate(device);
    if (user.isEmpty())
        return false;
    QString digits;
    for (int i = 0; i < name.size(); ++i) {
        const QChar c = name.at(i);
        if (c.isDigit())
            digits.append(c);
        else if (c != QLatin1Char(' ') && c != QLatin1Char('-'))
            return false;
    }
    return digits == user;
}

QString Names::get(const QString &jid)
{
    if (jid.isEmpty())
        return QString();
    const QHash<QString, QString>::const_iterator it = g_names.constFind(jid);
    if (it != g_names.constEnd())
        return it.value();
    if ((!g_meJid.isEmpty() && g_meJid == jid) || (!g_meLid.isEmpty() && g_meLid == jid))
        return QStringLiteral("Вы");
    return phone(jid);
}

void Names::setMe(const QString &jid, const QString &lid)
{
    g_meJid = jid;
    g_meLid = lid;
}

}} // namespace wa::text
