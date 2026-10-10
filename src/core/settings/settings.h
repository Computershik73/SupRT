#pragma once

// Настройки приложения - ini-файл в LocalState (QSettings, IniFormat):
// переживают перезапуск и обновление, удаляются вместе с приложением.
//
// Ключи и значения по умолчанию - те же, что у C#-приложения в
// ApplicationData.LocalSettings (Core/Settings.cs). Само хранилище другое:
// LocalSettings доступны только из WinRT, а core/ собран без него. Поэтому
// при первом запуске Qt-сборки поверх C#-сборки app/ один раз переносит
// значения из LocalSettings сюда (app/platform/settingsmigration.cpp) и
// отмечает это ключом migrated - иначе пропал бы прокси, а без него в
// России WhatsApp недоступен.
//
// Класс не QObject и не потокобезопасен: живёт на потоке окна (его держит
// WaSession), рабочим потокам значения передаются копиями.

#include <QtCore/QString>
#include <QtCore/QStringList>

class QSettings;

namespace wa {

class Settings
{
public:
    // file - полный путь к ini (LocalState\settings.ini).
    explicit Settings(const QString &file);
    ~Settings();

    // HTTP-прокси (CONNECT) и прочие виды. Где WhatsApp закрыт на уровне
    // сети - а в России он закрыт, - без него до сервера не достучаться.
    // Пустой узел - напрямую.
    QString proxyHost() const;
    void setProxyHost(const QString &value);
    int proxyPort() const;
    void setProxyPort(int value);
    // "http" (CONNECT), "https" (CONNECT по TLS до прокси), "socks5".
    QString proxyType() const;
    void setProxyType(const QString &value);
    QString proxyUser() const;
    void setProxyUser(const QString &value);
    QString proxyPassword() const;
    void setProxyPassword(const QString &value);

    // 0 - LovitTls, если он есть в пакете, иначе mbedTLS; 1 - только
    // LovitTls; 2 - только mbedTLS. Системный TLS не используется никогда.
    int tlsBackend() const;
    void setTlsBackend(int value);

    // Фотографии качаются сами, как только сообщение видно.
    bool autoPhotos() const;
    void setAutoPhotos(bool value);
    // Стикеры двигаются (анимированные WebP и Lottie).
    bool animateStickers() const;
    void setAnimateStickers(bool value);
    // Подробный журнал в выпускной сборке.
    bool detailedLog() const;
    void setDetailedLog(bool value);
    // Вся история с телефона при привязке, а не последние месяцы. Действует
    // со следующей привязки.
    bool fullHistory() const;
    void setFullHistory(bool value);
    // Отправлять ли «в сети» при подключении.
    bool showOnline() const;
    void setShowOnline(bool value);

    // Перенос из LocalSettings C#-приложения уже был.
    bool migrated() const;
    void setMigrated();

    // ===== ui1 =====
    // Недавние поиски по сообщениям, новые первыми (Sup: search/history).
    QStringList searchHistory() const;
    void setSearchHistory(const QStringList &value);
    // Недавние смайлы панели, новые первыми.
    QStringList recentEmoji() const;
    void setRecentEmoji(const QStringList &value);
    // ===== /ui1 =====

    // Записать на диск сейчас (QSettings иначе пишет при уничтожении).
    void sync();

private:
    QSettings *store_;

    Settings(const Settings &);
    Settings &operator=(const Settings &);
};

} // namespace wa
