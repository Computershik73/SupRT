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
    if (name.startsWith(QLatin1Char('+')))
        return;     // номер, а не имя
    g_names.insert(jid, name);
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
