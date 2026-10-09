#include "pch.h"
#include "pages/ChatPickerPage.xaml.h"

#include "forwardview.h"
#include "session.h"

using namespace WhatsApp;
using namespace Platform;
using namespace Windows::UI::Popups;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Navigation;

ChatPickerPage::ChatPickerPage()
{
    InitializeComponent();
}

void ChatPickerPage::OnNavigatedTo(NavigationEventArgs ^e)
{
    Page::OnNavigatedTo(e);
    wa::WaSession *s = App::session();
    const QStringList parts = qx::str(dynamic_cast<String ^>(e->Parameter)).split(QLatin1Char('\n'));
    if (s == nullptr || parts.size() < 2)
        return;

    wa::ForwardView *view = new wa::ForwardView(s->client(), parts.at(0), QStringList() << parts.at(1), s);
    view_ = view;
    DataContext = qx::wrap(view);

    WeakReference weak(this);
    QObject::connect(view, &wa::ForwardView::done, view, [weak]() {
        ChatPickerPage ^page = weak.Resolve<ChatPickerPage>();
        if (page != nullptr && page->Frame != nullptr && page->Frame->CanGoBack)
            page->Frame->GoBack();
    });
    QObject::connect(view, &wa::ForwardView::failed, view, [](const QString &title, const QString &text) {
        try {
            MessageDialog ^dialog = ref new MessageDialog(qx::str(text), qx::str(title));
            dialog->ShowAsync();
        } catch (Exception ^) {
            // Другой диалог уже открыт.
        }
    });
    view->load();
}

void ChatPickerPage::OnNavigatedFrom(NavigationEventArgs ^e)
{
    if (wa::ForwardView *view = view_.data())
        view->deleteLater();
    view_ = nullptr;
    Page::OnNavigatedFrom(e);
}

void ChatPickerPage::OnPicked(Object ^, ItemClickEventArgs ^e)
{
    if (wa::ForwardView *view = view_.data())
        view->forwardTo(qx::rowOf(e->ClickedItem));
}
