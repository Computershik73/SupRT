#include "pch.h"
#include "pages/MessageSearchPage.xaml.h"

#include "pages/ChatPage.xaml.h"

#include "searchview.h"
#include "session.h"

using namespace WhatsApp;
using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Input;
using namespace Windows::UI::Xaml::Interop;
using namespace Windows::UI::Xaml::Navigation;

namespace
{
    // Найденное ближе этого к концу показано - следующая страница.
    const int kLoadAhead = 10;
}

MessageSearchPage::MessageSearchPage()
{
    InitializeComponent();
    // Тот же поиск при возврате из чата (Sup: результаты остаются под чатом):
    // страница - из кэша кадра, с прежним объектом.
    NavigationCacheMode = Windows::UI::Xaml::Navigation::NavigationCacheMode::Enabled;
    Results->ContainerContentChanging += ref new TypedEventHandler<ListViewBase ^, ContainerContentChangingEventArgs ^>(
        [](ListViewBase ^sender, ContainerContentChangingEventArgs ^args) {
            if (args->InRecycleQueue)
                return;
            wa::SearchModel *model = qx::unwrap<wa::SearchModel>(sender->ItemsSource);
            wa::SearchView *view = qx::unwrap<wa::SearchView>(sender->DataContext);
            if (model != nullptr && view != nullptr && int(args->ItemIndex) >= model->count() - kLoadAhead)
                view->loadMore();
        });
}

void MessageSearchPage::OnNavigatedTo(NavigationEventArgs ^e)
{
    Page::OnNavigatedTo(e);
    wa::WaSession *s = App::session();
    if (s == nullptr)
        return;
    // Возврат из чата: объект тот же (его отпускает только уход «назад»).
    // Новый поиск (страница из кэша) - новый объект.
    if (QObject *old = qx::unwrap(DataContext)) {
        if (e->NavigationMode == NavigationMode::Back)
            return;
        old->deleteLater();
        DataContext = nullptr;
    }
    const QString query = qx::str(dynamic_cast<String ^>(e->Parameter));
    DataContext = qx::wrap(s->createSearchView(query));
    if (query.isEmpty())
        QueryBox->Focus(Windows::UI::Xaml::FocusState::Programmatic);
}

void MessageSearchPage::OnNavigatedFrom(NavigationEventArgs ^e)
{
    // Вперёд в чат - поиск остаётся (Sup: назад - те же результаты); назад -
    // объект прочь.
    if (e->NavigationMode == NavigationMode::Back) {
        if (QObject *view = qx::unwrap(DataContext))
            view->deleteLater();
        DataContext = nullptr;
    }
    Page::OnNavigatedFrom(e);
}

void MessageSearchPage::OnQueryKeyDown(Object ^, KeyRoutedEventArgs ^e)
{
    if (e->Key != Windows::System::VirtualKey::Enter)
        return;
    e->Handled = true;
    // Sup: Enter - запомнить запрос и убрать клавиатуру.
    if (wa::SearchView *view = qx::unwrap<wa::SearchView>(DataContext))
        view->submit();
    Results->Focus(Windows::UI::Xaml::FocusState::Programmatic);
}

void MessageSearchPage::OnHistoryClick(Object ^, ItemClickEventArgs ^e)
{
    String ^query = dynamic_cast<String ^>(e->ClickedItem);
    wa::SearchView *view = qx::unwrap<wa::SearchView>(DataContext);
    if (query != nullptr && view != nullptr)
        view->setQuery(qx::str(query));
}

void MessageSearchPage::OnHitClick(Object ^, ItemClickEventArgs ^e)
{
    // Sup openHit: запрос - в недавние, чат - у найденного сообщения.
    wa::SearchView *view = qx::unwrap<wa::SearchView>(DataContext);
    if (view == nullptr)
        return;
    const QString key = view->open(qx::rowOf(e->ClickedItem));
    if (!key.isEmpty())
        this->Frame->Navigate(TypeName(ChatPage::typeid), qx::str(key));
}
