#include "pch_qt.h"
#include "settingsview.h"

#include "session.h"
#include "json/jsonread.h"
#include "log/log.h"
#include "net/proxyaddress.h"
#include "settings/settings.h"
#include "wa/waclient.h"

namespace wa {
namespace {

int kindIndex(const QString &type)
{
    return type == QLatin1String("socks5") ? SettingsView::Socks5Proxy
         : type == QLatin1String("https") ? SettingsView::HttpsProxy
         : SettingsView::HttpProxy;
}

QString kindName(int index)
{
    return index == SettingsView::Socks5Proxy ? QStringLiteral("socks5")
         : index == SettingsView::HttpsProxy ? QStringLiteral("https")
         : QStringLiteral("http");
}

} // namespace

SettingsView::SettingsView(WaSession *session, QObject *parent)
    : QObject(parent)
    , session_(session)
    , proxyType_(HttpProxy)
    , tlsBackend_(0)
    , logoutBusy_(false)
{
    // Поля - как сохранено (OnNavigatedTo в C#).
    const Settings *s = settings();
    if (s) {
        proxyType_ = kindIndex(s->proxyType());
        proxyHost_ = s->proxyHost();
        proxyPort_ = s->proxyPort() > 0 ? QString::number(s->proxyPort()) : QString();
        proxyUser_ = s->proxyUser();
        proxyPassword_ = s->proxyPassword();
        tlsBackend_ = s->tlsBackend();
    }

    connect(session_, &WaSession::meChanged, this, &SettingsView::meChanged);
    connect(session_, &WaSession::stateChanged, this, &SettingsView::refreshNetworkInfo);

    // Своей учётной записи ещё нет (не было "me" - соединение не открывалось
    // с запуска): ядро знает её из сохранённого входа.
    WaClient *client = session_->client();
    if (client->me().isEmpty() && client->isCreated())
        client->refreshMe(this, ReplyHandler());

    refreshNetworkInfo();
}

Settings *SettingsView::settings() const
{
    return session_->settings();
}

// ----- учётная запись -----

QString SettingsView::meName() const
{
    const QString name = session_->client()->me().isEmpty() ? QString() : session_->meName();
    return name.isEmpty() ? QStringLiteral("не выполнен вход") : name;
}

QString SettingsView::mePhone() const
{
    return session_->client()->me().isEmpty() ? QString() : session_->mePhone();
}

// ----- прокси -----
// Сеттеры не нормализуют значение: XAML прочёл бы его обратно, и каретка
// в поле прыгнула бы.

void SettingsView::setProxyType(int value)
{
    if (value < HttpProxy || value > Socks5Proxy || value == proxyType_)
        return;     // -1 - ComboBox без выбора, пока его строят
    proxyType_ = value;
    Q_EMIT proxyTypeChanged();
}

void SettingsView::setProxyHost(const QString &value)
{
    if (value == proxyHost_)
        return;
    proxyHost_ = value;
    Q_EMIT proxyHostChanged();
}

void SettingsView::setProxyPort(const QString &value)
{
    if (value == proxyPort_)
        return;
    proxyPort_ = value;
    Q_EMIT proxyPortChanged();
}

void SettingsView::setProxyUser(const QString &value)
{
    if (value == proxyUser_)
        return;
    proxyUser_ = value;
    Q_EMIT proxyUserChanged();
}

void SettingsView::setProxyPassword(const QString &value)
{
    if (value == proxyPassword_)
        return;
    proxyPassword_ = value;
    Q_EMIT proxyPasswordChanged();
}

// ----- TLS -----

void SettingsView::setTlsBackend(int value)
{
    if (value == tlsBackend_)
        return;
    tlsBackend_ = value;
    Q_EMIT tlsChanged();
}

void SettingsView::setTlsAuto(bool on)
{
    if (on)
        setTlsBackend(0);
}

void SettingsView::setTlsLovit(bool on)
{
    if (on)
        setTlsBackend(1);
}

void SettingsView::setTlsMbed(bool on)
{
    if (on)
        setTlsBackend(2);
}

void SettingsView::refreshNetworkInfo()
{
    SettingsView *self = this;
    session_->client()->networkInfo(this, [self](const Reply &r) {
        QString text;
        if (r.ok) {
            const QJsonObject info = r.object();
            const QString session = json::str(info, "lastSession");
            const QString proxy = json::str(info, "proxy");
            text = json::flag(info, "lovitTls") ? QStringLiteral("LovitTls есть в пакете")
                                                : QStringLiteral("LovitTls в этом пакете нет (используется mbedTLS)");
            text += session.isEmpty() ? QStringLiteral(".") : QStringLiteral(".\nПоследнее соединение: ") + session;
            // Прокси - как его понимает ядро (без логина и пароля).
            if (!proxy.isEmpty())
                text += QStringLiteral("\nПрокси: ") + proxy;
            text += QStringLiteral("\nСостояние: ") + self->session_->state();
        } else {
            text = r.error;
        }
        if (text == self->networkInfo_)
            return;
        self->networkInfo_ = text;
        Q_EMIT self->networkInfoChanged();
    });
}

void SettingsView::save()
{
    Settings *s = settings();
    if (!s)
        return;
    const net::ProxyChoice c = net::resolve(kindName(proxyType_), proxyHost_, proxyPort_,
                                            proxyUser_, proxyPassword_);
    if (!c.error.isEmpty()) {
        Q_EMIT alert(QString(), c.error);
        return;
    }

    // Поля - как сохранено, чтобы было видно, что разобралось.
    setProxyType(kindIndex(c.type));
    setProxyHost(c.host);
    setProxyPort(c.host.isEmpty() ? QString() : QString::number(c.port));
    setProxyUser(c.user);
    setProxyPassword(c.password);

    s->setProxyType(c.type);
    s->setProxyHost(c.host);
    s->setProxyPort(c.port);
    s->setProxyUser(c.user);
    s->setProxyPassword(c.password);
    s->setTlsBackend(tlsBackend_);
    s->sync();

    const QString problem = WaClient::applyNetwork(WaClient::proxyUrl(*s), tlsBackend_);
    session_->reconnectNow();
    // Логин и пароль в журнал не пишутся.
    Log::write(QStringLiteral("net"), QStringLiteral("настройки сети: прокси ")
               + (c.host.isEmpty() ? QStringLiteral("нет")
                                   : c.type + QLatin1Char(' ') + c.host + QLatin1Char(':') + QString::number(c.port))
               + (c.user.isEmpty() ? QString() : QStringLiteral(" (с логином)"))
               + QStringLiteral(", TLS ") + QString::number(tlsBackend_));
    if (!c.host.isEmpty() && !problem.isEmpty())
        Q_EMIT alert(QStringLiteral("Адрес прокси не подходит"), problem);
    refreshNetworkInfo();
}

// ----- переключатели -----

bool SettingsView::autoPhotos() const { return settings() && settings()->autoPhotos(); }
bool SettingsView::animateStickers() const { return settings() && settings()->animateStickers(); }
bool SettingsView::showOnline() const { return settings() && settings()->showOnline(); }
bool SettingsView::fullHistory() const { return settings() && settings()->fullHistory(); }
bool SettingsView::detailedLog() const { return settings() && settings()->detailedLog(); }

void SettingsView::setAutoPhotos(bool on)
{
    if (!settings() || on == autoPhotos())
        return;
    settings()->setAutoPhotos(on);
    Q_EMIT togglesChanged();
}

void SettingsView::setAnimateStickers(bool on)
{
    if (!settings() || on == animateStickers())
        return;
    settings()->setAnimateStickers(on);
    Q_EMIT togglesChanged();
}

void SettingsView::setShowOnline(bool on)
{
    // Ядру - сразу: «в сети» только пока приложение впереди и это разрешено.
    if (!settings() || on == showOnline())
        return;
    settings()->setShowOnline(on);
    session_->applyPresence();
    Q_EMIT togglesChanged();
}

void SettingsView::setFullHistory(bool on)
{
    // Действует со следующего входа по QR-коду (syncFullHistory).
    if (!settings() || on == fullHistory())
        return;
    settings()->setFullHistory(on);
    Q_EMIT togglesChanged();
}

void SettingsView::setDetailedLog(bool on)
{
    if (!settings() || on == detailedLog())
        return;
    settings()->setDetailedLog(on);
    Log::setDetailed(on);
    Q_EMIT togglesChanged();
}

// ----- выход -----

void SettingsView::logout()
{
    if (logoutBusy_)
        return;
    logoutBusy_ = true;
    Q_EMIT canLogoutChanged();
    SettingsView *self = this;
    session_->client()->logout(this, [self](const Reply &r) {
        self->logoutBusy_ = false;
        Q_EMIT self->canLogoutChanged();
        if (!r.ok) {
            Log::fail(QStringLiteral("app"), QStringLiteral("выход"), r.error);
            Q_EMIT self->alert(QStringLiteral("Не вышло"), r.error);
            return;
        }
        // 1 - WhatsApp не ответил за 20 с: стёрто только здесь. Что делать на
        // телефоне, скажет сессия (событие logged_out дошло раньше ответа, а
        // эта страница к тому времени, может быть, уже ушла).
        Log::write(QStringLiteral("app"), r.value == 1 ? QStringLiteral("выход: только здесь, телефону не сказали")
                                                       : QStringLiteral("выход: устройство отвязано"));
        Q_EMIT self->loggedOut();
    });
}

} // namespace wa
