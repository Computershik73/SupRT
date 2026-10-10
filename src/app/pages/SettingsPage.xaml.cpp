#include "pch.h"
#include "pages/SettingsPage.xaml.h"

#include "pages/AboutPage.xaml.h"
#include "pages/LogPage.xaml.h"
#include "pages/LoginPage.xaml.h"
#include "pages/ProfilePage.xaml.h"
#include "platform/back.h"
#include "platform/dialogs.h"

#include "session.h"
#include "settingsview.h"

using namespace WhatsApp;
using namespace Platform;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Interop;
using namespace Windows::UI::Xaml::Navigation;

SettingsPage::SettingsPage()
{
    InitializeComponent();
}

void SettingsPage::OnNavigatedTo(NavigationEventArgs ^e)
{
    Page::OnNavigatedTo(e);
    wa::WaSession *s = App::session();
    if (s == nullptr)
        return;
    wa::SettingsView *view = s->createSettingsView();
    QObject::connect(view, &wa::SettingsView::alert, view, [](const QString &title, const QString &text) {
        Dialogs::show(title, text);
    });
    WeakReference weak(this);
    QObject::connect(view, &wa::SettingsView::loggedOut, view, [weak]() {
        if (SettingsPage ^page = weak.Resolve<SettingsPage>())
            page->toLogin();
    });
    DataContext = qx::wrap(view);
}

void SettingsPage::OnNavigatedFrom(NavigationEventArgs ^e)
{
    if (QObject *view = qx::unwrap(DataContext))
        view->deleteLater();
    Page::OnNavigatedFrom(e);
}

void SettingsPage::OnAccountTapped(Object ^, Windows::UI::Xaml::Input::TappedRoutedEventArgs ^)
{
    // ui2: свой профиль - только когда учётная запись есть.
    wa::WaSession *s = App::session();
    if (s != nullptr && !s->mePhone().isEmpty())
        this->Frame->Navigate(TypeName(ProfilePage::typeid));
}

void SettingsPage::OnLog(Object ^, RoutedEventArgs ^)
{
    this->Frame->Navigate(TypeName(LogPage::typeid));
}

void SettingsPage::OnAbout(Object ^, RoutedEventArgs ^)
{
    this->Frame->Navigate(TypeName(AboutPage::typeid));
}

void SettingsPage::OnLogout(Object ^, RoutedEventArgs ^)
{
    WeakReference weak(this);
    Dialogs::confirm(QStringLiteral("Отвязать устройство и стереть переписку на нём?"), QStringLiteral("выйти"),
                     [weak]() {
        SettingsPage ^page = weak.Resolve<SettingsPage>();
        wa::SettingsView *view = page != nullptr ? qx::unwrap<wa::SettingsView>(page->DataContext) : nullptr;
        if (view != nullptr)
            view->logout();
    });
}

// Выход удался: вход заново, а «назад» вести некуда. Если ядро успело
// раньше (событие logged_out), App уже перешёл на страницу входа.
void SettingsPage::toLogin()
{
    Windows::UI::Xaml::Controls::Frame ^frame = this->Frame;
    if (frame == nullptr || dynamic_cast<LoginPage ^>(frame->Content) != nullptr)
        return;
    frame->Navigate(TypeName(LoginPage::typeid));
    frame->BackStack->Clear();
    Back::update();
}
