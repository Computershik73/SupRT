#include "pch_qt.h"
#include "settings/settings.h"

#include <QtCore/QSettings>

namespace wa {
namespace {

const char kProxyHost[] = "proxyHost";
const char kProxyPort[] = "proxyPort";
const char kProxyType[] = "proxyType";
const char kProxyUser[] = "proxyUser";
const char kProxyPassword[] = "proxyPassword";
const char kTlsBackend[] = "tlsBackend";
const char kAutoPhotos[] = "autoPhotos";
const char kAnimateStickers[] = "animateStickers";
const char kDetailedLog[] = "detailedLog";
const char kFullHistory[] = "fullHistory";
const char kShowOnline[] = "showOnline";
const char kMigrated[] = "migratedFromLocalSettings";

QString key(const char *name) { return QLatin1String(name); }

} // namespace

Settings::Settings(const QString &file)
    : store_(new QSettings(file, QSettings::IniFormat))
{
}

Settings::~Settings()
{
    store_->sync();
    delete store_;
}

QString Settings::proxyHost() const { return store_->value(key(kProxyHost), QString()).toString(); }
void Settings::setProxyHost(const QString &value) { store_->setValue(key(kProxyHost), value); }

int Settings::proxyPort() const { return store_->value(key(kProxyPort), 0).toInt(); }
void Settings::setProxyPort(int value) { store_->setValue(key(kProxyPort), value); }

QString Settings::proxyType() const
{
    const QString v = store_->value(key(kProxyType), QStringLiteral("http")).toString();
    return v.isEmpty() ? QStringLiteral("http") : v;
}
void Settings::setProxyType(const QString &value)
{
    store_->setValue(key(kProxyType), value.isEmpty() ? QStringLiteral("http") : value);
}

QString Settings::proxyUser() const { return store_->value(key(kProxyUser), QString()).toString(); }
void Settings::setProxyUser(const QString &value) { store_->setValue(key(kProxyUser), value); }

QString Settings::proxyPassword() const { return store_->value(key(kProxyPassword), QString()).toString(); }
void Settings::setProxyPassword(const QString &value) { store_->setValue(key(kProxyPassword), value); }

int Settings::tlsBackend() const { return store_->value(key(kTlsBackend), 0).toInt(); }
void Settings::setTlsBackend(int value) { store_->setValue(key(kTlsBackend), value); }

bool Settings::autoPhotos() const { return store_->value(key(kAutoPhotos), true).toBool(); }
void Settings::setAutoPhotos(bool value) { store_->setValue(key(kAutoPhotos), value); }

bool Settings::animateStickers() const { return store_->value(key(kAnimateStickers), true).toBool(); }
void Settings::setAnimateStickers(bool value) { store_->setValue(key(kAnimateStickers), value); }

bool Settings::detailedLog() const { return store_->value(key(kDetailedLog), false).toBool(); }
void Settings::setDetailedLog(bool value) { store_->setValue(key(kDetailedLog), value); }

bool Settings::fullHistory() const { return store_->value(key(kFullHistory), true).toBool(); }
void Settings::setFullHistory(bool value) { store_->setValue(key(kFullHistory), value); }

bool Settings::showOnline() const { return store_->value(key(kShowOnline), true).toBool(); }
void Settings::setShowOnline(bool value) { store_->setValue(key(kShowOnline), value); }

bool Settings::migrated() const { return store_->value(key(kMigrated), false).toBool(); }
void Settings::setMigrated() { store_->setValue(key(kMigrated), true); }

void Settings::sync()
{
    store_->sync();
}

// ===== ui1 =====
// Списки строк - как QSettings пишет их в ini сам (запятые и кавычки он
// экранирует).

QStringList Settings::searchHistory() const
{
    return store_->value(QStringLiteral("searchHistory")).toStringList();
}

void Settings::setSearchHistory(const QStringList &value)
{
    store_->setValue(QStringLiteral("searchHistory"), value);
}

QStringList Settings::recentEmoji() const
{
    return store_->value(QStringLiteral("recentEmoji")).toStringList();
}

void Settings::setRecentEmoji(const QStringList &value)
{
    store_->setValue(QStringLiteral("recentEmoji"), value);
}
// ===== /ui1 =====

} // namespace wa
