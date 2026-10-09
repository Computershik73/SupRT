#include "pch.h"
#include "platform/back.h"

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Navigation;

namespace WhatsApp { namespace Back {
namespace {

// Только поток окна. В куче и не освобождается: на WP8.1 статические
// деструкторы при выходе не выполняются, а на столе выполнились бы после
// того, как XAML уже разобран.
std::function<bool ()> *g_pageHandler = new std::function<bool ()>();

// true - нажатие обработано здесь.
bool handle()
{
    if (*g_pageHandler && (*g_pageHandler)())
        return true;
    Frame ^frame = dynamic_cast<Frame ^>(Window::Current->Content);
    if (frame == nullptr || !frame->CanGoBack)
        return false;
    frame->GoBack();
    return true;
}

#if WINAPI_FAMILY != WINAPI_FAMILY_PHONE_APP
void showArrow(bool shown)
{
    try {
        Windows::UI::Core::SystemNavigationManager::GetForCurrentView()->AppViewBackButtonVisibility =
            shown ? Windows::UI::Core::AppViewBackButtonVisibility::Visible
                  : Windows::UI::Core::AppViewBackButtonVisibility::Collapsed;
    } catch (Exception ^) {
    }
}
#endif

} // namespace

void attach(Frame ^frame)
{
#if WINAPI_FAMILY == WINAPI_FAMILY_PHONE_APP
    (void)frame;
    using namespace Windows::Phone::UI::Input;
    HardwareButtons::BackPressed += ref new EventHandler<BackPressedEventArgs ^>([](Object ^, BackPressedEventArgs ^e) {
        if (handle())
            e->Handled = true;
    });
#else
    // Окно у представления уже есть (OnLaunched): GetForCurrentView() без
    // окна падает в чужом коде, поэтому не раньше.
    using namespace Windows::UI::Core;
    try {
        SystemNavigationManager::GetForCurrentView()->BackRequested +=
            ref new EventHandler<BackRequestedEventArgs ^>([](Object ^, BackRequestedEventArgs ^e) {
                if (handle())
                    e->Handled = true;
            });
    } catch (Exception ^) {
        return;
    }
    WeakReference weak(frame);
    frame->Navigated += ref new NavigatedEventHandler([weak](Object ^, NavigationEventArgs ^) {
        if (Frame ^f = weak.Resolve<Frame>())
            showArrow(f->CanGoBack);
    });
    showArrow(frame->CanGoBack);
#endif
}

void setPageHandler(const std::function<bool ()> &handler)
{
    *g_pageHandler = handler;
}

void clearPageHandler()
{
    *g_pageHandler = std::function<bool ()>();
}

void update()
{
#if WINAPI_FAMILY != WINAPI_FAMILY_PHONE_APP
    if (Frame ^frame = dynamic_cast<Frame ^>(Window::Current->Content))
        showArrow(frame->CanGoBack);
#endif
}

}} // namespace WhatsApp::Back
