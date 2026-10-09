#include "pch.h"
#include "pages/ChatPage.xaml.h"

#include "session.h"

using namespace WhatsApp;
using namespace Platform;
using namespace Windows::UI::Xaml::Navigation;

ChatPage::ChatPage()
{
    InitializeComponent();
}

void ChatPage::OnNavigatedTo(NavigationEventArgs ^e)
{
    Page::OnNavigatedTo(e);
    const QString jid = qx::str(dynamic_cast<String ^>(e->Parameter));
    wa::WaSession *s = App::session();
    // Заголовок чата - прописными, как у официального клиента.
    TitleText->Text = qx::str((s ? s->chatTitle(jid) : jid).toUpper());
}
