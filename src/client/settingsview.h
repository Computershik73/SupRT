#pragma once

// Страница настроек (Pages/SettingsPage.xaml.cs C#-приложения): DataContext
// SettingsPage, свой на каждое открытие (WaSession::createSettingsView;
// страница отпускает его deleteLater, уходя).
//
// Сеть и прочее устроены по-разному, как и в C#:
//   * прокси и TLS - черновик: поля читаются из настроек при открытии и
//     правятся только здесь, а в настройки и в ядро уходят по «сохранить и
//     переподключиться» (save). Полдела в настройках - это прокси, который
//     не работает: сохранять по одной букве нельзя;
//   * переключатели (фото, стикеры, «в сети», вся история, подробный
//     журнал) пишутся сразу, как Toggled в C#: каждый - законченное решение.
//
// Сохранение разбирает адрес, вставленный в поле узла целиком
// (core/net/proxyaddress), и пишет разобранное обратно в поля - видно, что
// поняли. Неверный порт - сообщение (alert) и ничего не сохраняется. Адрес,
// который ядро не приняло (wa_last_error после wa_set_proxy_url), - тоже
// сообщение, но сохраняется: ядро такой адрес держит и падает с его
// ошибкой, а не идёт мимо прокси.
//
// Вид прокси - номер в ComboBox (SelectedIndex: 0 HTTP, 1 HTTPS, 2 SOCKS5;
// SelectedItem TwoWay через мост не работает). TLS - три RadioButton, каждый
// со своим bool: XAML снимает отметку с соседей сам и пишет им false - это
// пропускается, выбор - только по true.
//
// Сведения о сети (wa_network_info: есть ли LovitTls, последнее
// TLS-соединение, прокси) - с рабочего потока ядра и заново при каждой
// смене состояния соединения: после «переподключиться» видно, чем кончилось.

#include <QtCore/QObject>
#include <QtCore/QString>

namespace wa {

class Settings;
class WaSession;

class SettingsView : public QObject
{
    Q_OBJECT
    // учётная запись
    Q_PROPERTY(QString meName READ meName NOTIFY meChanged)
    Q_PROPERTY(QString mePhone READ mePhone NOTIFY meChanged)
    // прокси (черновик до save)
    Q_PROPERTY(int proxyType READ proxyType WRITE setProxyType NOTIFY proxyTypeChanged)
    Q_PROPERTY(QString proxyHost READ proxyHost WRITE setProxyHost NOTIFY proxyHostChanged)
    Q_PROPERTY(QString proxyPort READ proxyPort WRITE setProxyPort NOTIFY proxyPortChanged)
    Q_PROPERTY(QString proxyUser READ proxyUser WRITE setProxyUser NOTIFY proxyUserChanged)
    Q_PROPERTY(QString proxyPassword READ proxyPassword WRITE setProxyPassword NOTIFY proxyPasswordChanged)
    // шифрование (черновик до save)
    Q_PROPERTY(bool tlsAuto READ tlsAuto WRITE setTlsAuto NOTIFY tlsChanged)
    Q_PROPERTY(bool tlsLovit READ tlsLovit WRITE setTlsLovit NOTIFY tlsChanged)
    Q_PROPERTY(bool tlsMbed READ tlsMbed WRITE setTlsMbed NOTIFY tlsChanged)
    Q_PROPERTY(QString networkInfo READ networkInfo NOTIFY networkInfoChanged)
    // переписка и диагностика (пишутся сразу)
    Q_PROPERTY(bool autoPhotos READ autoPhotos WRITE setAutoPhotos NOTIFY togglesChanged)
    Q_PROPERTY(bool animateStickers READ animateStickers WRITE setAnimateStickers NOTIFY togglesChanged)
    Q_PROPERTY(bool showOnline READ showOnline WRITE setShowOnline NOTIFY togglesChanged)
    Q_PROPERTY(bool fullHistory READ fullHistory WRITE setFullHistory NOTIFY togglesChanged)
    Q_PROPERTY(bool detailedLog READ detailedLog WRITE setDetailedLog NOTIFY togglesChanged)
    Q_PROPERTY(bool canLogout READ canLogout NOTIFY canLogoutChanged)

public:
    enum ProxyKind { HttpProxy = 0, HttpsProxy = 1, Socks5Proxy = 2 };

    explicit SettingsView(WaSession *session, QObject *parent = nullptr);

    QString meName() const;
    QString mePhone() const;

    int proxyType() const { return proxyType_; }
    void setProxyType(int value);
    QString proxyHost() const { return proxyHost_; }
    void setProxyHost(const QString &value);
    QString proxyPort() const { return proxyPort_; }
    void setProxyPort(const QString &value);
    QString proxyUser() const { return proxyUser_; }
    void setProxyUser(const QString &value);
    QString proxyPassword() const { return proxyPassword_; }
    void setProxyPassword(const QString &value);

    bool tlsAuto() const { return tlsBackend_ == 0; }
    void setTlsAuto(bool on);
    bool tlsLovit() const { return tlsBackend_ == 1; }
    void setTlsLovit(bool on);
    bool tlsMbed() const { return tlsBackend_ == 2; }
    void setTlsMbed(bool on);
    QString networkInfo() const { return networkInfo_; }

    bool autoPhotos() const;
    void setAutoPhotos(bool on);
    bool animateStickers() const;
    void setAnimateStickers(bool on);
    bool showOnline() const;
    void setShowOnline(bool on);
    bool fullHistory() const;
    void setFullHistory(bool on);
    bool detailedLog() const;
    void setDetailedLog(bool on);

    bool canLogout() const { return !logoutBusy_; }

    // «Сохранить и переподключиться».
    Q_INVOKABLE void save();
    Q_INVOKABLE void refreshNetworkInfo();
    // Отвязать устройство - страница уже спросила подтверждения.
    void logout();

Q_SIGNALS:
    void meChanged();
    void proxyTypeChanged();
    void proxyHostChanged();
    void proxyPortChanged();
    void proxyUserChanged();
    void proxyPasswordChanged();
    void tlsChanged();
    void networkInfoChanged();
    void togglesChanged();
    void canLogoutChanged();

    // Для страницы: показать сообщение (MessageDialog); title может быть пуст.
    void alert(const QString &title, const QString &text);
    // Выход удался: на страницу входа, назад некуда.
    void loggedOut();

private:
    void setTlsBackend(int value);
    Settings *settings() const;

    WaSession *session_;
    int proxyType_;
    QString proxyHost_;
    QString proxyPort_;
    QString proxyUser_;
    QString proxyPassword_;
    int tlsBackend_;
    QString networkInfo_;
    bool logoutBusy_;
};

} // namespace wa
