#include "pch_qt.h"
#include "wa/coreapi.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace wa {
namespace {

// Заполняется один раз на потоке окна до запуска любого другого потока -
// дальше только читается, поэтому без блокировок.
CoreApi g_api;
bool g_loaded = false;

} // namespace

bool loadCore(QString *error)
{
    if (g_loaded)
        return true;

#ifdef WA_CORE_IMPORT
#define WA_CORE_BIND(name) g_api.name = &::name;
    WA_CORE_FUNCTIONS(WA_CORE_BIND)
    WA_CORE_ACTIONS_FUNCTIONS(WA_CORE_BIND)
#undef WA_CORE_BIND
    Q_UNUSED(error);
#else
    // Пакетная DLL - из корня пакета. На столе (тесты) пакета нет.
#if WINAPI_FAMILY_PARTITION(WINAPI_PARTITION_DESKTOP)
    HMODULE module = LoadLibraryW(L"WaCore.dll");
#else
    HMODULE module = LoadPackagedLibrary(L"WaCore.dll", 0);
#endif
    if (!module) {
        if (error)
            *error = QStringLiteral("WaCore.dll: LoadPackagedLibrary, code %1").arg(GetLastError());
        return false;
    }
    QStringList missing;
#define WA_CORE_BIND(name) \
    g_api.name = reinterpret_cast<decltype(&::name)>(GetProcAddress(module, #name)); \
    if (!g_api.name) missing.append(QLatin1String(#name));
    WA_CORE_FUNCTIONS(WA_CORE_BIND)
    WA_CORE_ACTIONS_FUNCTIONS(WA_CORE_BIND)
#undef WA_CORE_BIND
    if (!missing.isEmpty()) {
        // Старое ядро в пакете: без любой из функций половина приложения
        // упала бы позже, на первом же вызове.
        if (error)
            *error = QStringLiteral("WaCore.dll: no ") + missing.join(QStringLiteral(", "));
        return false;
    }
#endif
    g_loaded = true;
    return true;
}

bool coreLoaded()
{
    return g_loaded;
}

const CoreApi &core()
{
    return g_api;
}

QByteArray takeBuffer(char *buffer, int length)
{
    if (!buffer)
        return QByteArray();
    const QByteArray copy(buffer, length > 0 ? length : 0);
    g_api.wa_free(buffer);
    return copy;
}

QString coreError()
{
    if (!g_loaded)
        return QString();
    const char *text = g_api.wa_last_error();
    return text ? QString::fromUtf8(text) : QString();
}

QString coreVersion()
{
    if (!g_loaded)
        return QString();
    const char *text = g_api.wa_version();
    return text ? QString::fromUtf8(text) : QString();
}

} // namespace wa
