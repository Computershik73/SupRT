#include "pch.h"
#include "pages/MessageInfoPage.xaml.h"

#include "messageinfoview.h"
#include "session.h"

using namespace WhatsApp;
using namespace Platform;
using namespace Windows::UI::Xaml::Navigation;

MessageInfoPage::MessageInfoPage()
{
    InitializeComponent();
}

void MessageInfoPage::OnNavigatedTo(NavigationEventArgs ^e)
{
    Page::OnNavigatedTo(e);
    wa::WaSession *s = App::session();
    const QString parameter = qx::str(dynamic_cast<String ^>(e->Parameter));
    const int split = parameter.indexOf(QLatin1Char('\n'));
    if (s == nullptr || split <= 0)
        return;
    DataContext = qx::wrap(s->createMessageInfoView(parameter.left(split), parameter.mid(split + 1)));
}

void MessageInfoPage::OnNavigatedFrom(NavigationEventArgs ^e)
{
    if (QObject *view = qx::unwrap(DataContext))
        view->deleteLater();
    Page::OnNavigatedFrom(e);
}
