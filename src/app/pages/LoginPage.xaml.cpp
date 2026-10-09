#include "pch.h"
#include "pages/LoginPage.xaml.h"

#include "pages/MainPage.xaml.h"
#include "pages/SettingsPage.xaml.h"
#include "platform/back.h"

#include "session.h"

using namespace WhatsApp;
using namespace Platform;
using namespace Windows::UI::Core;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Interop;
using namespace Windows::UI::Xaml::Navigation;

LoginPage::LoginPage()
{
    InitializeComponent();
}

void LoginPage::OnNavigatedTo(NavigationEventArgs ^e)
{
    Page::OnNavigatedTo(e);
    wa::WaSession *s = App::session();
    if (s == nullptr)
        return;
    s->loginShown();
    // Сигнал opened приходит один раз, и App переходит по нему, только если
    // вход на экране. Связали, пока впереди были настройки сети, - вернувшись,
    // уходим сами (C#: OnState(WaClient.Current.State) здесь же). Только при
    // возврате «назад»: после «выйти» в настройках сюда приходят новым
    // переходом, а ядро ещё до события logged_out числит вход и связь - без
    // этой проверки страница отправила бы обратно к старому списку чатов.
    if (e->NavigationMode == NavigationMode::Back && s->registered() && s->connected())
        leaveIfSignedIn();
}

void LoginPage::leaveIfSignedIn()
{
    // После этого перехода, а не посреди него (сюда приходят и «назад»):
    // переход изнутри OnNavigatedTo правил бы историю, которую кадр ещё
    // меняет.
    WeakReference weak(this);
    Dispatcher->RunAsync(CoreDispatcherPriority::Normal, ref new DispatchedHandler([weak]() {
        LoginPage ^page = weak.Resolve<LoginPage>();
        wa::WaSession *s = App::session();
        if (page == nullptr || s == nullptr || !s->registered() || !s->connected())
            return;
        Windows::UI::Xaml::Controls::Frame ^frame = page->Frame;
        if (frame == nullptr || frame->Content != static_cast<Object ^>(page))
            return;     // за это время ушли сами
        frame->Navigate(TypeName(MainPage::typeid));
        frame->BackStack->Clear();
        Back::update();
    }));
}

// Фокус - самой странице: иначе на столе его забирает поле номера, а
// человеку в первую очередь нужен QR-код, не клавиатура.
void LoginPage::OnLoaded(Object ^, RoutedEventArgs ^)
{
    Focus(Windows::UI::Xaml::FocusState::Programmatic);
}

void LoginPage::OnNetworkSettings(Object ^, RoutedEventArgs ^)
{
    this->Frame->Navigate(TypeName(SettingsPage::typeid));
}

void LoginPage::OnQrTapped(Object ^, Windows::UI::Xaml::Input::TappedRoutedEventArgs ^)
{
    // Пока код на экране, ядру это ничего не меняет.
    if (wa::WaSession *s = App::session())
        s->reconnectNow();
}
