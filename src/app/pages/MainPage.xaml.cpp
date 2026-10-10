#include "pch.h"
#include "pages/MainPage.xaml.h"

#include "pages/AboutPage.xaml.h"
#include "pages/ChatPage.xaml.h"
#include "pages/LogPage.xaml.h"
#include "pages/MessageSearchPage.xaml.h"
#include "pages/NewChatPage.xaml.h"
#include "pages/NewGroupPage.xaml.h"
#include "pages/ProfilePage.xaml.h"
#include "pages/SettingsPage.xaml.h"
#include "platform/back.h"

#include "chatlistmodel.h"
#include "contactlistmodel.h"
#include "session.h"

using namespace WhatsApp;
using namespace Platform;
using namespace concurrency;
using namespace Windows::Foundation;
using namespace Windows::UI::Popups;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Input;
using namespace Windows::UI::Xaml::Interop;
using namespace Windows::UI::Xaml::Navigation;

namespace
{
    MenuFlyoutItem ^menuItem(const QString &text, const std::function<void ()> &action)
    {
        MenuFlyoutItem ^item = ref new MenuFlyoutItem();
        item->Text = qx::str(text);
        item->Click += ref new RoutedEventHandler([action](Object ^, RoutedEventArgs ^) { action(); });
        return item;
    }

    void confirmDelete(const QString &jid, const QString &title)
    {
        MessageDialog ^ask = ref new MessageDialog(
            qx::str(QStringLiteral("Удалить чат «") + title + QStringLiteral("» на всех ваших устройствах?")));
        ask->Commands->Append(ref new UICommand(L"удалить", nullptr, PropertyValue::CreateInt32(1)));
        ask->Commands->Append(ref new UICommand(L"отмена", nullptr, PropertyValue::CreateInt32(0)));
        ask->DefaultCommandIndex = 1;
        ask->CancelCommandIndex = 1;
        try {
            create_task(ask->ShowAsync()).then([jid](task<IUICommand ^> shown) {
                try {
                    IUICommand ^answer = shown.get();
                    IBox<int> ^id = answer != nullptr ? dynamic_cast<IBox<int> ^>(answer->Id) : nullptr;
                    if (id != nullptr && id->Value == 1) {
                        if (wa::WaSession *s = App::session())
                            s->deleteChat(jid);
                    }
                } catch (Exception ^) {
                }
            });
        } catch (Exception ^) {
            // Уже открыт другой диалог.
        }
    }
}

MainPage::MainPage()
{
    InitializeComponent();
    NavigationCacheMode = Windows::UI::Xaml::Navigation::NavigationCacheMode::Required;
}

void MainPage::OnNavigatedTo(NavigationEventArgs ^e)
{
    Page::OnNavigatedTo(e);
    WeakReference weak(this);
    Back::setPageHandler([weak]() {
        MainPage ^page = weak.Resolve<MainPage>();
        return page != nullptr && page->closeSearch();
    });
    // Пока был открыт чат, его прочитали - список догоняет (как в C#).
    if (wa::WaSession *s = App::session())
        s->reloadChats();
}

void MainPage::OnNavigatedFrom(NavigationEventArgs ^e)
{
    Back::clearPageHandler();
    Page::OnNavigatedFrom(e);
}

void MainPage::OnBannerTapped(Object ^, TappedRoutedEventArgs ^)
{
    if (wa::WaSession *s = App::session())
        s->reconnectNow();
}

void MainPage::OnTabChanged(Object ^, SelectionChangedEventArgs ^)
{
    if (wa::WaSession *s = App::session())
        s->setTab(Tabs->SelectedIndex);
}

void MainPage::OnChatClick(Object ^sender, ItemClickEventArgs ^e)
{
    ListView ^list = dynamic_cast<ListView ^>(sender);
    wa::ChatListModel *model = list != nullptr ? qx::unwrap<wa::ChatListModel>(list->ItemsSource) : nullptr;
    const QString jid = model ? model->jidAt(qx::rowOf(e->ClickedItem)) : QString();
    if (!jid.isEmpty())
        this->Frame->Navigate(TypeName(ChatPage::typeid), qx::str(jid));
}

void MainPage::OnContactClick(Object ^, ItemClickEventArgs ^e)
{
    wa::ContactListModel *model = qx::unwrap<wa::ContactListModel>(ContactList->ItemsSource);
    const QString jid = model ? model->jidAt(qx::rowOf(e->ClickedItem)) : QString();
    if (!jid.isEmpty())
        this->Frame->Navigate(TypeName(ChatPage::typeid), qx::str(jid));
}

void MainPage::OnRowHolding(Object ^sender, HoldingRoutedEventArgs ^e)
{
    if (e->HoldingState != Windows::UI::Input::HoldingState::Started)
        return;
    showRowMenu(sender, dynamic_cast<FrameworkElement ^>(e->OriginalSource));
}

void MainPage::OnRowRightTapped(Object ^sender, RightTappedRoutedEventArgs ^e)
{
    showRowMenu(sender, dynamic_cast<FrameworkElement ^>(e->OriginalSource));
}

void MainPage::showRowMenu(Object ^sender, FrameworkElement ^source)
{
    wa::WaSession *s = App::session();
    ListView ^list = dynamic_cast<ListView ^>(sender);
    if (s == nullptr || list == nullptr || source == nullptr)
        return;
    wa::ChatListModel *model = qx::unwrap<wa::ChatListModel>(list->ItemsSource);
    if (model == nullptr)
        return;
    const QString jid = model->jidAt(qx::rowOf(source->DataContext));
    if (jid.isEmpty())
        return;

    MenuFlyout ^menu = ref new MenuFlyout();
    menu->Items->Append(menuItem(s->chatPinned(jid) ? QStringLiteral("открепить") : QStringLiteral("закрепить"),
                                 [jid]() { if (wa::WaSession *x = App::session()) x->pin(jid); }));
    menu->Items->Append(menuItem(s->chatArchived(jid) ? QStringLiteral("из архива") : QStringLiteral("в архив"),
                                 [jid]() { if (wa::WaSession *x = App::session()) x->archive(jid); }));
    menu->Items->Append(menuItem(s->chatUnread(jid) ? QStringLiteral("прочитано") : QStringLiteral("непрочитано"),
                                 [jid]() { if (wa::WaSession *x = App::session()) x->toggleRead(jid); }));
    menu->Items->Append(menuItem(s->chatMuted(jid) ? QStringLiteral("включить звук")
                                                   : QStringLiteral("без звука на 8 часов"),
                                 [jid]() { if (wa::WaSession *x = App::session()) x->toggleMute(jid); }));
    const QString title = s->chatTitle(jid);
    menu->Items->Append(menuItem(QStringLiteral("удалить чат"), [jid, title]() { confirmDelete(jid, title); }));
    menu->ShowAt(source);
}

bool MainPage::closeSearch()
{
    if (SearchBox->Visibility != Windows::UI::Xaml::Visibility::Visible)
        return false;
    SearchBox->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
    SearchMessagesLink->Visibility = Windows::UI::Xaml::Visibility::Collapsed;     // ui1
    if (wa::WaSession *s = App::session())
        s->closeSearch();
    return true;
}

void MainPage::OnSearch(Object ^, RoutedEventArgs ^)
{
    if (closeSearch())
        return;
    SearchBox->Visibility = Windows::UI::Xaml::Visibility::Visible;
    SearchMessagesLink->Visibility = Windows::UI::Xaml::Visibility::Visible;       // ui1
    SearchBox->Focus(Windows::UI::Xaml::FocusState::Programmatic);
}

void MainPage::OnSearchMessages(Object ^, RoutedEventArgs ^)
{
    // ui1 (Sup SearchPage): то, что набрано для чатов, - по сообщениям.
    wa::WaSession *s = App::session();
    const QString query = s != nullptr ? s->search().trimmed() : QString();
    this->Frame->Navigate(TypeName(MessageSearchPage::typeid), qx::str(query));
}

void MainPage::OnNewChat(Object ^, RoutedEventArgs ^)
{
    this->Frame->Navigate(TypeName(NewChatPage::typeid));
}

void MainPage::OnNewGroup(Object ^, RoutedEventArgs ^)
{
    this->Frame->Navigate(TypeName(NewGroupPage::typeid));
}

void MainPage::OnProfile(Object ^, RoutedEventArgs ^)
{
    // ui2: свой профиль (Sup MyProfilePage).
    this->Frame->Navigate(TypeName(ProfilePage::typeid));
}

void MainPage::OnSettings(Object ^, RoutedEventArgs ^)
{
    this->Frame->Navigate(TypeName(SettingsPage::typeid));
}

void MainPage::OnRefresh(Object ^, RoutedEventArgs ^)
{
    if (wa::WaSession *s = App::session())
        s->refresh();
}

void MainPage::OnLog(Object ^, RoutedEventArgs ^)
{
    this->Frame->Navigate(TypeName(LogPage::typeid));
}

void MainPage::OnAbout(Object ^, RoutedEventArgs ^)
{
    this->Frame->Navigate(TypeName(AboutPage::typeid));
}
