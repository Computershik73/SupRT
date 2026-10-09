#include "pch.h"
#include "pages/NewChatPage.xaml.h"

#include "pages/ChatPage.xaml.h"

#include "newchatview.h"
#include "session.h"

using namespace WhatsApp;
using namespace Platform;
using namespace Windows::UI::Xaml::Interop;
using namespace Windows::UI::Xaml::Navigation;

NewChatPage::NewChatPage()
{
    InitializeComponent();
}

void NewChatPage::OnNavigatedTo(NavigationEventArgs ^e)
{
    Page::OnNavigatedTo(e);
    wa::WaSession *s = App::session();
    if (s == nullptr)
        return;
    wa::NewChatView *view = s->createNewChatView();
    WeakReference weak(this);
    QObject::connect(view, &wa::NewChatView::found, view, [weak](const QString &jid) {
        NewChatPage ^page = weak.Resolve<NewChatPage>();
        if (page != nullptr && page->Frame != nullptr)
            page->Frame->Navigate(TypeName(ChatPage::typeid), qx::str(jid));
    });
    DataContext = qx::wrap(view);
}

void NewChatPage::OnNavigatedFrom(NavigationEventArgs ^e)
{
    if (QObject *view = qx::unwrap(DataContext))
        view->deleteLater();
    Page::OnNavigatedFrom(e);
}
