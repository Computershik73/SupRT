#include "pch_qt.h"
#include "media/lovit.h"

#include <QtCore/QMutex>

#include "log/log.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace wa { namespace media {
namespace {

// Состояние - на уровне модуля: создаётся при загрузке, до первого потока.
QMutex g_mutex;
WebPApi g_webp;
LottieApi g_lottie;
bool g_webpTried = false;
bool g_webpLoaded = false;
bool g_lottieTried = false;
bool g_lottieLoaded = false;

HMODULE loadLibrary(const wchar_t *name)
{
#if WINAPI_FAMILY_PARTITION(WINAPI_PARTITION_DESKTOP)
    return LoadLibraryW(name);
#else
    return LoadPackagedLibrary(name, 0);
#endif
}

template <class F>
bool bind(HMODULE module, const char *name, F *slot, QStringList *missing)
{
    *slot = reinterpret_cast<F>(GetProcAddress(module, name));
    if (!*slot)
        missing->append(QLatin1String(name));
    return *slot != nullptr;
}

void report(const QString &library, const QString &why)
{
    Log::fail(QStringLiteral("img"), library + QStringLiteral(" не загрузилась"), why);
}

} // namespace

const WebPApi *webpApi()
{
    QMutexLocker lock(&g_mutex);
    if (g_webpTried)
        return g_webpLoaded ? &g_webp : nullptr;
    g_webpTried = true;
    HMODULE module = loadLibrary(L"LovitWebP.dll");
    if (!module) {
        report(QStringLiteral("LovitWebP.dll"), QStringLiteral("код %1").arg(GetLastError()));
        return nullptr;
    }
    QStringList missing;
    bind(module, "lovit_webp_is_webp", &g_webp.isWebP, &missing);
    bind(module, "lovit_webp_size", &g_webp.size, &missing);
    bind(module, "lovit_webp_decode_scaled", &g_webp.decodeScaled, &missing);
    bind(module, "lovit_webp_free", &g_webp.freePixels, &missing);
    bind(module, "lovit_webp_is_animated", &g_webp.isAnimated, &missing);
    bind(module, "lovit_webp_anim_open", &g_webp.animOpen, &missing);
    bind(module, "lovit_webp_anim_next", &g_webp.animNext, &missing);
    bind(module, "lovit_webp_anim_reset", &g_webp.animReset, &missing);
    bind(module, "lovit_webp_anim_close", &g_webp.animClose, &missing);
    if (!missing.isEmpty()) {
        report(QStringLiteral("LovitWebP.dll"), QStringLiteral("нет ") + missing.join(QStringLiteral(", ")));
        return nullptr;
    }
    g_webpLoaded = true;
    return &g_webp;
}

const LottieApi *lottieApi()
{
    QMutexLocker lock(&g_mutex);
    if (g_lottieTried)
        return g_lottieLoaded ? &g_lottie : nullptr;
    g_lottieTried = true;
    HMODULE module = loadLibrary(L"LovitLottie.dll");
    if (!module) {
        report(QStringLiteral("LovitLottie.dll"), QStringLiteral("код %1").arg(GetLastError()));
        return nullptr;
    }
    QStringList missing;
    bind(module, "lovit_lottie_open", &g_lottie.open, &missing);
    bind(module, "lovit_lottie_frames", &g_lottie.frames, &missing);
    bind(module, "lovit_lottie_rate", &g_lottie.rate, &missing);
    bind(module, "lovit_lottie_render", &g_lottie.render, &missing);
    bind(module, "lovit_lottie_fault", &g_lottie.fault, &missing);
    bind(module, "lovit_lottie_close", &g_lottie.close, &missing);
    if (!missing.isEmpty()) {
        report(QStringLiteral("LovitLottie.dll"), QStringLiteral("нет ") + missing.join(QStringLiteral(", ")));
        return nullptr;
    }
    g_lottieLoaded = true;
    return &g_lottie;
}

}} // namespace wa::media
