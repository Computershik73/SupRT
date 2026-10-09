#include "pch_qt.h"
#include "net/proxyaddress.h"

#include <QtCore/QByteArray>
#include <QtCore/QUrl>

namespace wa { namespace net {
namespace {

// Как int.TryParse в C#: пробелы по краям и знак можно, иначе - 0.
int number(const QString &text)
{
    bool ok = false;
    const int value = text.trimmed().toInt(&ok, 10);
    return ok ? value : 0;
}

// Как Uri.UnescapeDataString: только %XX (UTF-8), «+» не трогается.
QString unescape(const QString &text)
{
    return QUrl::fromPercentEncoding(text.toUtf8());
}

} // namespace

ProxyAddress ProxyAddress::parse(const QString &text)
{
    ProxyAddress a;
    QString s = text.trimmed();

    const int scheme = s.indexOf(QStringLiteral("://"));
    if (scheme > 0) {
        const QString name = s.left(scheme).toLower();
        a.type = name.startsWith(QLatin1String("socks")) ? QStringLiteral("socks5")
               : name == QLatin1String("https") ? QStringLiteral("https")
               : QStringLiteral("http");
        s = s.mid(scheme + 3);
    }

    const int slash = s.indexOf(QLatin1Char('/'));
    if (slash >= 0)
        s = s.left(slash);

    const int at = s.lastIndexOf(QLatin1Char('@'));
    if (at >= 0) {
        const QString info = s.left(at);
        s = s.mid(at + 1);
        const int colon = info.indexOf(QLatin1Char(':'));
        a.hasUser = true;
        a.user = unescape(colon >= 0 ? info.left(colon) : info);
        a.password = colon >= 0 ? unescape(info.mid(colon + 1)) : QString();
    }

    if (s.startsWith(QLatin1Char('['))) {
        const int close = s.indexOf(QLatin1Char(']'));
        if (close > 0) {
            a.host = s.mid(1, close - 1);
            const QString rest = s.mid(close + 1);
            if (rest.startsWith(QLatin1Char(':')))
                a.port = number(rest.mid(1));
            return a;
        }
    }

    const int first = s.indexOf(QLatin1Char(':'));
    const int last = s.lastIndexOf(QLatin1Char(':'));
    if (first > 0 && first == last) {
        a.port = number(s.mid(last + 1));
        s = s.left(last);
    }
    a.host = s;     // без двоеточия - имя или IPv4; с несколькими - голый IPv6
    return a;
}

ProxyChoice resolve(const QString &type, const QString &hostField, const QString &portText,
                    const QString &user, const QString &password)
{
    ProxyChoice c;
    c.type = type == QLatin1String("socks5") || type == QLatin1String("https") ? type : QStringLiteral("http");
    c.user = user;
    c.password = password;
    int port = number(portText);

    // Вставили адрес целиком - его схема, логин и порт важнее полей рядом.
    const ProxyAddress given = ProxyAddress::parse(hostField);
    if (!given.type.isEmpty())
        c.type = given.type;
    if (given.hasUser) {
        c.user = given.user;
        c.password = given.password;
    }
    if (given.port != 0)
        port = given.port;
    c.host = given.host;

    if (!c.host.isEmpty() && (port <= 0 || port > 65535)) {
        c.error = port == 0 ? QStringLiteral("Укажите порт прокси.")
                            : QStringLiteral("Порт прокси — число от 1 до 65535.");
        return c;
    }
    c.port = c.host.isEmpty() ? 0 : port;
    return c;
}

}} // namespace wa::net
