#include "pch.h"
#include "platform/settingsmigration.h"

#include "log/log.h"
#include "settings/settings.h"

using namespace Platform;
using namespace Windows::Foundation::Collections;
using namespace Windows::Storage;

namespace WhatsApp {
namespace {

bool readString(IPropertySet ^values, String ^key, QString *out)
{
    if (!values->HasKey(key))
        return false;
    String ^value = dynamic_cast<String ^>(values->Lookup(key));
    *out = qx::str(value);      // пустая строка в C++/CX - nullptr
    return true;
}

bool readInt(IPropertySet ^values, String ^key, int *out)
{
    if (!values->HasKey(key))
        return false;
    IBox<int> ^box = dynamic_cast<IBox<int> ^>(values->Lookup(key));
    if (box == nullptr)
        return false;
    *out = box->Value;
    return true;
}

bool readBool(IPropertySet ^values, String ^key, bool *out)
{
    if (!values->HasKey(key))
        return false;
    IBox<bool> ^box = dynamic_cast<IBox<bool> ^>(values->Lookup(key));
    if (box == nullptr)
        return false;
    *out = box->Value;
    return true;
}

} // namespace

void migrateLocalSettings(wa::Settings *settings)
{
    if (!settings || settings->migrated())
        return;
    int moved = 0;
    try {
        IPropertySet ^values = ApplicationData::Current->LocalSettings->Values;
        QString s;
        int i = 0;
        bool b = false;
        if (readString(values, L"proxyHost", &s)) { settings->setProxyHost(s); ++moved; }
        if (readInt(values, L"proxyPort", &i)) { settings->setProxyPort(i); ++moved; }
        if (readString(values, L"proxyType", &s)) { settings->setProxyType(s); ++moved; }
        if (readString(values, L"proxyUser", &s)) { settings->setProxyUser(s); ++moved; }
        if (readString(values, L"proxyPassword", &s)) { settings->setProxyPassword(s); ++moved; }
        if (readInt(values, L"tlsBackend", &i)) { settings->setTlsBackend(i); ++moved; }
        if (readBool(values, L"autoPhotos", &b)) { settings->setAutoPhotos(b); ++moved; }
        if (readBool(values, L"animateStickers", &b)) { settings->setAnimateStickers(b); ++moved; }
        if (readBool(values, L"detailedLog", &b)) { settings->setDetailedLog(b); ++moved; }
        if (readBool(values, L"fullHistory", &b)) { settings->setFullHistory(b); ++moved; }
        if (readBool(values, L"showOnline", &b)) { settings->setShowOnline(b); ++moved; }
    } catch (Exception ^e) {
        // Не вышло - не помечаем: попробуем при следующем запуске.
        wa::Log::fail(QStringLiteral("app"), QStringLiteral("перенос настроек"), qx::str(e->Message));
        return;
    }
    settings->setMigrated();
    settings->sync();
    wa::Log::write(QStringLiteral("app"), QStringLiteral("настройки C#-сборки перенесены: ")
                   + QString::number(moved) + QStringLiteral(" знач."));
}

} // namespace WhatsApp
