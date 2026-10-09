#include "pch.h"
#include "platform/systemtray.h"

#include "log/log.h"
#include "session.h"

using namespace Platform;

namespace WhatsApp { namespace SystemTray {
namespace {

#if WINAPI_FAMILY == WINAPI_FAMILY_PHONE_APP
void update(wa::WaSession *session)
{
    using namespace Windows::UI::ViewManagement;
    try {
        StatusBarProgressIndicator ^p = StatusBar::GetForCurrentView()->ProgressIndicator;
        const QString text = session->trayText();
        if (text.isEmpty()) {
            p->HideAsync();
            return;
        }
        p->Text = qx::str(text);
        const double progress = session->trayProgress();
        // null - бегущие точки, число - полоса.
        p->ProgressValue = progress < 0 ? nullptr : ref new Box<double>(progress);
        p->ShowAsync();
    } catch (Exception ^e) {
        wa::Log::write(QStringLiteral("app"), QStringLiteral("системная строка: ") + qx::str(e->Message));
    }
}
#endif

} // namespace

void attach(wa::WaSession *session)
{
#if WINAPI_FAMILY == WINAPI_FAMILY_PHONE_APP
    QObject::connect(session, &wa::WaSession::trayChanged, [session]() { update(session); });
    update(session);
#else
    (void)session;
#endif
}

}} // namespace WhatsApp::SystemTray
