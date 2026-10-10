#include "pch.h"
#include "pages/ChatMediaPage.xaml.h"

#include "pages/ChatPage.xaml.h"
#include "pages/PhotoPage.xaml.h"
#include "pages/VideoPage.xaml.h"
#include "platform/dialogs.h"

#include "chatmediaview.h"
#include "log/log.h"
#include "session.h"

using namespace WhatsApp;
using namespace Platform;
using namespace concurrency;
using namespace Windows::Foundation;
using namespace Windows::Storage;
using namespace Windows::System;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Input;
using namespace Windows::UI::Xaml::Interop;
using namespace Windows::UI::Xaml::Navigation;

namespace
{
    // Строка ближе этого к концу показана - следующая страница.
    const int kLoadAhead = 12;

    MenuFlyoutItem ^menuItem(const QString &text, const std::function<void ()> &action)
    {
        MenuFlyoutItem ^item = ref new MenuFlyoutItem();
        item->Text = qx::str(text);
        item->Click += ref new RoutedEventHandler([action](Object ^, RoutedEventArgs ^) { action(); });
        return item;
    }
}

ChatMediaPage::ChatMediaPage()
{
    InitializeComponent();
    watchEnd(MediaGrid);
    watchEnd(FilesList);
    watchEnd(LinksList);
    watchEnd(AudioList);
}

void ChatMediaPage::OnNavigatedTo(NavigationEventArgs ^e)
{
    Page::OnNavigatedTo(e);
    wa::WaSession *s = App::session();
    const QString jid = qx::str(dynamic_cast<String ^>(e->Parameter));
    if (s == nullptr || jid.isEmpty())
        return;
    wa::ChatMediaView *view = s->createChatMediaView(jid);
    WeakReference weak(this);
    QObject::connect(view, &wa::ChatMediaView::photoRequested, view, [weak, jid](const QString &id) {
        if (ChatMediaPage ^page = weak.Resolve<ChatMediaPage>())
            page->Frame->Navigate(TypeName(PhotoPage::typeid), qx::str(jid + QLatin1Char('\n') + id));
    });
    QObject::connect(view, &wa::ChatMediaView::videoRequested, view, [weak, jid](const QString &id) {
        if (ChatMediaPage ^page = weak.Resolve<ChatMediaPage>())
            page->Frame->Navigate(TypeName(VideoPage::typeid), qx::str(jid + QLatin1Char('\n') + id));
    });
    QObject::connect(view, &wa::ChatMediaView::documentReady, view, [weak](const QString &path) {
        if (ChatMediaPage ^page = weak.Resolve<ChatMediaPage>())
            page->openDocument(path);
    });
    QObject::connect(view, &wa::ChatMediaView::linkRequested, view, [](const QString &url) {
        try {
            Launcher::LaunchUriAsync(ref new Uri(qx::str(url)));
        } catch (Exception ^e) {
            wa::Log::write(QStringLiteral("chat"), QStringLiteral("ссылка не открылась: ") + qx::str(e->Message));
        }
    });
    QObject::connect(view, &wa::ChatMediaView::failed, view, [](const QString &title, const QString &text) {
        Dialogs::show(title, text);
    });
    DataContext = qx::wrap(view);
    view->activate(Tabs->SelectedIndex >= 0 ? Tabs->SelectedIndex : 0);
}

void ChatMediaPage::OnNavigatedFrom(NavigationEventArgs ^e)
{
    if (QObject *view = qx::unwrap(DataContext))
        view->deleteLater();
    Page::OnNavigatedFrom(e);
}

void ChatMediaPage::OnTabChanged(Object ^, SelectionChangedEventArgs ^)
{
    if (wa::ChatMediaView *view = qx::unwrap<wa::ChatMediaView>(DataContext))
        view->activate(Tabs->SelectedIndex);
}

void ChatMediaPage::watchEnd(ListViewBase ^list)
{
    // Строка у конца списка получила контейнер - следующая страница.
    list->ContainerContentChanging += ref new TypedEventHandler<ListViewBase ^, ContainerContentChangingEventArgs ^>(
        [](ListViewBase ^sender, ContainerContentChangingEventArgs ^args) {
            if (args->InRecycleQueue)
                return;
            wa::ChatMediaModel *model = qx::unwrap<wa::ChatMediaModel>(sender->ItemsSource);
            if (model != nullptr && int(args->ItemIndex) >= model->count() - kLoadAhead)
                model->loadMore();
        });
}

void ChatMediaPage::OnGridSizeChanged(Object ^, SizeChangedEventArgs ^e)
{
    // По три в ряд (Sup: content.width / 3), квадратом.
    ItemsWrapGrid ^panel = dynamic_cast<ItemsWrapGrid ^>(MediaGrid->ItemsPanelRoot);
    if (panel == nullptr || e->NewSize.Width <= 0)
        return;
    const double side = qMax(60.0, (e->NewSize.Width - 19) / 3.0);
    panel->ItemWidth = side;
    panel->ItemHeight = side;
}

void ChatMediaPage::OnItemClick(Object ^sender, ItemClickEventArgs ^e)
{
    wa::ChatMediaView *view = qx::unwrap<wa::ChatMediaView>(DataContext);
    ListViewBase ^list = dynamic_cast<ListViewBase ^>(sender);
    wa::ChatMediaModel *model = list != nullptr ? qx::unwrap<wa::ChatMediaModel>(list->ItemsSource) : nullptr;
    const int row = qx::rowOf(e->ClickedItem);
    if (view == nullptr || model == nullptr || row < 0 || row >= model->count())
        return;
    view->open(Tabs->SelectedIndex, model->at(row).id);
}

void ChatMediaPage::OnItemHolding(Object ^sender, HoldingRoutedEventArgs ^e)
{
    if (e->HoldingState != Windows::UI::Input::HoldingState::Started)
        return;
    showMenu(sender, dynamic_cast<FrameworkElement ^>(e->OriginalSource));
}

void ChatMediaPage::OnItemRightTapped(Object ^sender, RightTappedRoutedEventArgs ^e)
{
    showMenu(sender, dynamic_cast<FrameworkElement ^>(e->OriginalSource));
}

void ChatMediaPage::showMenu(Object ^sender, FrameworkElement ^source)
{
    // Sup: удержание - «показать в чате».
    ListViewBase ^list = dynamic_cast<ListViewBase ^>(sender);
    wa::ChatMediaModel *model = list != nullptr ? qx::unwrap<wa::ChatMediaModel>(list->ItemsSource) : nullptr;
    if (model == nullptr || source == nullptr)
        return;
    const int row = qx::rowOf(source->DataContext);
    if (row < 0 || row >= model->count())
        return;
    const QString chat = model->chat();
    const QString id = model->at(row).id;
    WeakReference weak(this);
    MenuFlyout ^menu = ref new MenuFlyout();
    menu->Items->Append(menuItem(QStringLiteral("показать в чате"), [weak, chat, id]() {
        if (ChatMediaPage ^page = weak.Resolve<ChatMediaPage>())
            ChatPage::show(page->Frame, chat, id);
    }));
    menu->ShowAt(source);
}

void ChatMediaPage::openDocument(const QString &path)
{
    // Открывает система (как документ в чате).
    task<StorageFile ^> open;
    try {
        open = create_task(StorageFile::GetFileFromPathAsync(qx::str(path)));
    } catch (Exception ^e) {
        Dialogs::show(QStringLiteral("Документ не открыть"), qx::str(e->Message));
        return;
    }
    open.then([](StorageFile ^file) {
        LauncherOptions ^options = ref new LauncherOptions();
        options->DisplayApplicationPicker = false;
        return Launcher::LaunchFileAsync(file, options);
    }).then([](task<bool> launched) {
        try {
            if (!launched.get())
                Dialogs::show(QString(), QStringLiteral("Нет приложения, которое открывает такие файлы."));
        } catch (Exception ^e) {
            Dialogs::show(QStringLiteral("Документ не открыть"), qx::str(e->Message));
        }
    }, task_continuation_context::use_current());
}
