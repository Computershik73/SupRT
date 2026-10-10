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
    if (looksLikeNumber(name))
        return;     // номер (или цифры LID), а не имя
    g_names.insert(jid, name);
}

bool Names::looksLikeNumber(const QString &name)
{
    if (name.startsWith(QLatin1Char('+')))
        return true;
    // ui1: одни цифры (и, может быть, пробелы и дефисы) - цифры LID, которыми
    // ядро называет человека без имени.
    bool digit = false;
    for (int i = 0; i < name.size(); ++i) {
        const QChar c = name.at(i);
        if (c.isDigit())
            digit = true;
        else if (c != QLatin1Char(' ') && c != QLatin1Char('-'))
            return false;
    }
    return digit;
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
