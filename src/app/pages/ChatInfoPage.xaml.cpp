#include "pch.h"
#include "pages/ChatInfoPage.xaml.h"

#include "pages/MainPage.xaml.h"
#include "platform/back.h"
#include "platform/dialogs.h"

#include "chatinfoview.h"
#include "session.h"

using namespace WhatsApp;
using namespace Platform;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Interop;
using namespace Windows::UI::Xaml::Media;
using namespace Windows::UI::Xaml::Navigation;

ChatInfoPage::ChatInfoPage()
{
    InitializeComponent();
}

void ChatInfoPage::OnNavigatedTo(NavigationEventArgs ^e)
{
    Page::OnNavigatedTo(e);
    wa::WaSession *s = App::session();
    const QString jid = qx::str(dynamic_cast<String ^>(e->Parameter));
    if (s == nullptr || jid.isEmpty())
        return;
    wa::ChatInfoView *view = s->createChatInfoView(jid);

    const quint32 argb = view->avatarColor();
    AvatarBox->Background = ref new SolidColorBrush(Windows::UI::ColorHelper::FromArgb(
        quint8(argb >> 24), quint8(argb >> 16), quint8(argb >> 8), quint8(argb)));

    QObject::connect(view, &wa::ChatInfoView::alert, view, [](const QString &title, const QString &text) {
        Dialogs::show(title, text);
    });
    WeakReference weak(this);
    QObject::connect(view, &wa::ChatInfoView::deleted, view, [weak]() {
        if (ChatInfoPage ^page = weak.Resolve<ChatInfoPage>())
            page->toChats();
    });
    DataContext = qx::wrap(view);
}

void ChatInfoPage::OnNavigatedFrom(NavigationEventArgs ^e)
{
    if (QObject *view = qx::unwrap(DataContext))
        view->deleteLater();
    Page::OnNavigatedFrom(e);
}

void ChatInfoPage::OnClear(Object ^, RoutedEventArgs ^)
{
    WeakReference weak(this);
    Dialogs::confirm(QStringLiteral("Очистить историю этого чата на всех ваших устройствах?"),
                     QStringLiteral("очистить"), [weak]() {
        ChatInfoPage ^page = weak.Resolve<ChatInfoPage>();
        if (wa::ChatInfoView *view = page != nullptr ? qx::unwrap<wa::ChatInfoView>(page->DataContext) : nullptr)
            view->clearHistory();
    });
}

void ChatInfoPage::OnDelete(Object ^, RoutedEventArgs ^)
{
    WeakReference weak(this);
    Dialogs::confirm(QStringLiteral("Удалить чат на всех ваших устройствах?"), QStringLiteral("удалить"), [weak]() {
        ChatInfoPage ^page = weak.Resolve<ChatInfoPage>();
        if (wa::ChatInfoView *view = page != nullptr ? qx::unwrap<wa::ChatInfoView>(page->DataContext) : nullptr)
            view->deleteChat();
    });
}

// Чата больше нет: в список, а «назад» - не в удалённый чат.
void ChatInfoPage::toChats()
{
    Windows::UI::Xaml::Controls::Frame ^frame = this->Frame;
    if (frame == nullptr || frame->Content != static_cast<Object ^>(this))
        return;
    frame->Navigate(TypeName(MainPage::typeid));
    frame->BackStack->Clear();
    Back::update();
}
