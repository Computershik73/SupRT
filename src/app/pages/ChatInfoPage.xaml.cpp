#include "pch.h"
#include "pages/ChatInfoPage.xaml.h"

#include "pages/ChatMediaPage.xaml.h"
#include "pages/ChatPage.xaml.h"
#include "pages/MainPage.xaml.h"
#include "pages/PhotoPage.xaml.h"
#include "platform/back.h"
#include "platform/calls.h"
#include "platform/dialogs.h"

#include "chatinfoview.h"
#include "session.h"

using namespace WhatsApp;
using namespace Platform;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Input;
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
    // ui2: звонить можно с телефона (8.1, Windows 10 Mobile), со стола - нет.
    view->setCanCall(Calls::available());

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
    // ui1: чат LID слит в номер - сведения номера.
    QObject::connect(view, &wa::ChatInfoView::reopenAs, view, [weak](const QString &jid) {
        if (ChatInfoPage ^page = weak.Resolve<ChatInfoPage>())
            page->reopenAs(qx::str(jid));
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

// ===== ui1 =====

void ChatInfoPage::OnAvatarTapped(Object ^, TappedRoutedEventArgs ^)
{
    // Sup: большая - на весь экран (маленькую из списка - нет смысла).
    wa::ChatInfoView *view = qx::unwrap<wa::ChatInfoView>(DataContext);
    if (view != nullptr && view->fullAvatar() && !view->avatar().isEmpty())
        this->Frame->Navigate(TypeName(PhotoPage::typeid), qx::str(QStringLiteral("file\n") + view->avatar()));
}

void ChatInfoPage::OnMedia(Object ^, RoutedEventArgs ^)
{
    if (wa::ChatInfoView *view = qx::unwrap<wa::ChatInfoView>(DataContext))
        this->Frame->Navigate(TypeName(ChatMediaPage::typeid), qx::str(view->jid()));
}

void ChatInfoPage::OnMemberClick(Object ^, ItemClickEventArgs ^e)
{
    // Sup: участник - его чат (мы сами - никуда).
    wa::ChatInfoView *view = qx::unwrap<wa::ChatInfoView>(DataContext);
    const QString jid = view != nullptr ? view->memberChat(qx::rowOf(e->ClickedItem)) : QString();
    if (!jid.isEmpty())
        this->Frame->Navigate(TypeName(ChatPage::typeid), qx::str(jid));
}

// ===== ui2 =====

void ChatInfoPage::OnCall(Object ^, RoutedEventArgs ^)
{
    // Sup: строка номера - tel:. Звонит человек сам, на экране звонка системы.
    wa::ChatInfoView *view = qx::unwrap<wa::ChatInfoView>(DataContext);
    if (view != nullptr && view->callable())
        Calls::call(view->callNumber(), view->title());
}

void ChatInfoPage::OnGroupClick(Object ^, ItemClickEventArgs ^e)
{
    // Sup: общая группа - её чат.
    wa::ChatInfoView *view = qx::unwrap<wa::ChatInfoView>(DataContext);
    const QString jid = view != nullptr ? view->groupChat(qx::rowOf(e->ClickedItem)) : QString();
    if (!jid.isEmpty())
        this->Frame->Navigate(TypeName(ChatPage::typeid), qx::str(jid));
}

// ===== /ui2 =====

void ChatInfoPage::reopenAs(String ^jid)
{
    Windows::UI::Xaml::Controls::Frame ^frame = this->Frame;
    if (frame == nullptr || frame->Content != static_cast<Object ^>(this))
        return;
    frame->Navigate(TypeName(ChatInfoPage::typeid), jid);
    auto stack = frame->BackStack;
    if (stack->Size > 0)
        stack->RemoveAt(stack->Size - 1);
    Back::update();
}
