#include "pch.h"
#include "pages/NewGroupPage.xaml.h"

#include "pages/ChatPage.xaml.h"
#include "platform/back.h"
#include "platform/dialogs.h"

#include "newgroupview.h"
#include "session.h"

using namespace WhatsApp;
using namespace Platform;
using namespace Windows::Foundation::Collections;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Interop;
using namespace Windows::UI::Xaml::Navigation;

NewGroupPage::NewGroupPage()
{
    InitializeComponent();
}

void NewGroupPage::OnNavigatedTo(NavigationEventArgs ^e)
{
    Page::OnNavigatedTo(e);
    wa::WaSession *s = App::session();
    if (s == nullptr)
        return;
    wa::NewGroupView *view = s->createNewGroupView();
    QObject::connect(view, &wa::NewGroupView::alert, view, [](const QString &title, const QString &text) {
        Dialogs::show(title, text);
    });
    WeakReference weak(this);
    QObject::connect(view, &wa::NewGroupView::canCreateChanged, view, [weak]() {
        if (NewGroupPage ^page = weak.Resolve<NewGroupPage>())
            page->updateCreateButton();
    });
    QObject::connect(view, &wa::NewGroupView::created, view, [weak](const QString &jid) {
        if (NewGroupPage ^page = weak.Resolve<NewGroupPage>())
            page->openGroup(qx::str(jid));
    });
    DataContext = qx::wrap(view);
    updateCreateButton();
}

void NewGroupPage::OnNavigatedFrom(NavigationEventArgs ^e)
{
    if (QObject *view = qx::unwrap(DataContext))
        view->deleteLater();
    Page::OnNavigatedFrom(e);
}

void NewGroupPage::OnSelectionChanged(Object ^, SelectionChangedEventArgs ^)
{
    wa::NewGroupView *view = qx::unwrap<wa::NewGroupView>(DataContext);
    if (view == nullptr)
        return;
    QStringList jids;
    IVector<Object ^> ^selected = People->SelectedItems;
    for (unsigned i = 0; i < selected->Size; ++i) {
        const QString jid = view->people()->jidAt(qx::rowOf(selected->GetAt(i)));
        if (!jid.isEmpty())
            jids.append(jid);
    }
    view->setSelected(jids);
}

void NewGroupPage::OnCreate(Object ^, RoutedEventArgs ^)
{
    if (wa::NewGroupView *view = qx::unwrap<wa::NewGroupView>(DataContext))
        view->create();
}

void NewGroupPage::updateCreateButton()
{
    wa::NewGroupView *view = qx::unwrap<wa::NewGroupView>(DataContext);
    CreateButton->IsEnabled = view != nullptr && view->canCreate();
}

void NewGroupPage::openGroup(String ^jid)
{
    Windows::UI::Xaml::Controls::Frame ^frame = this->Frame;
    if (frame == nullptr || frame->Content != static_cast<Object ^>(this))
        return;
    frame->Navigate(TypeName(ChatPage::typeid), jid);
    // «Назад» из новой группы ведёт в список, а не сюда.
    if (frame->BackStack->Size > 0)
        frame->BackStack->RemoveAt(frame->BackStack->Size - 1);
    Back::update();
}
