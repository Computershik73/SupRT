#include "pch.h"
#include "platform/calls.h"

#include "log/log.h"

using namespace Platform;

namespace WhatsApp { namespace Calls {

bool available()
{
#if WINAPI_FAMILY == WINAPI_FAMILY_PHONE_APP
    return true;
#else
    // Только телефон: на столе tel: открыл бы выбор приложения (или ничего).
    try {
        String ^family = Windows::System::Profile::AnalyticsInfo::VersionInfo->DeviceFamily;
        return family != nullptr && qx::str(family) == QLatin1String("Windows.Mobile");
    } catch (Exception ^) {
        return false;
    }
#endif
}

void call(const QString &number, const QString &name)
{
    if (number.isEmpty())
        return;
    try {
#if WINAPI_FAMILY == WINAPI_FAMILY_PHONE_APP
        Windows::ApplicationModel::Calls::PhoneCallManager::ShowPhoneCallUI(qx::str(number), qx::str(name));
#else
        (void)name;
        Windows::System::Launcher::LaunchUriAsync(
            ref new Windows::Foundation::Uri(qx::str(QStringLiteral("tel:") + number)));
#endif
    } catch (Exception ^e) {
        wa::Log::fail(QStringLiteral("app"), QStringLiteral("звонок"), qx::str(e->Message));
    }
}

}} // namespace WhatsApp::Calls
