#include "pch.h"
#include "pages/LoginPage.xaml.h"

#include "pages/StubPage.xaml.h"

#include "session.h"

using namespace WhatsApp;
using namespace Platform;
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
    if (wa::WaSession *s = App::session())
        s->loginShown();
}

// Фокус - самой странице: иначе на столе его забирает поле номера, а
// человеку в первую очередь нужен QR-код, не клавиатура.
void LoginPage::OnLoaded(Object ^, RoutedEventArgs ^)
{
    Focus(Windows::UI::Xaml::FocusState::Programmatic);
}

void LoginPage::OnNetworkSettings(Object ^, RoutedEventArgs ^)
{
    this->Frame->Navigate(TypeName(StubPage::typeid), ref new String(L"настройки"));
}
