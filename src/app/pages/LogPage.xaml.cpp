#include "pch.h"
#include "pages/LogPage.xaml.h"

#include <QtCore/QTimer>

#include "platform/filepicking.h"

#include "logview.h"
#include "session.h"

using namespace WhatsApp;
using namespace Platform;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Navigation;

namespace
{
    // Запасной путь, если размер текста не сменился (Task.Delay(100) в C#).
    const int kScrollDelayMs = 100;
}

LogPage::LogPage()
    : scrollPending_(false)
{
    InitializeComponent();
}

void LogPage::OnNavigatedTo(NavigationEventArgs ^e)
{
    Page::OnNavigatedTo(e);
    wa::WaSession *s = App::session();
    if (s == nullptr)
        return;
    wa::LogView *view = s->createLogView();
    WeakReference weak(this);
    QObject::connect(view, &wa::LogView::textChanged, view, [view, weak]() {
        if (LogPage ^page = weak.Resolve<LogPage>())
            page->textChanged();
        QTimer::singleShot(kScrollDelayMs, view, [weak]() {
            LogPage ^page = weak.Resolve<LogPage>();
            if (page != nullptr && page->scrollPending_)
                page->scrollToEnd();
        });
    });
    QObject::connect(view, &wa::LogView::saveReady, view, [](const QString &text) {
        FilePicking::saveText(L"whatsapp-log.txt", qx::str(text), FilePicking::Saved());
    });
    DataContext = qx::wrap(view);
}

void LogPage::OnNavigatedFrom(NavigationEventArgs ^e)
{
    if (QObject *view = qx::unwrap(DataContext))
        view->deleteLater();
    Page::OnNavigatedFrom(e);
}

void LogPage::textChanged()
{
    scrollPending_ = true;
}

void LogPage::OnTextSizeChanged(Object ^, SizeChangedEventArgs ^)
{
    if (scrollPending_)
        scrollToEnd();
}

void LogPage::scrollToEnd()
{
    Scroller->UpdateLayout();
    const double end = Scroller->ScrollableHeight;
    Scroller->ChangeView(nullptr, ref new Box<double>(end), nullptr, true);
    // Ноль - текст ещё не в разметке (или весь виден): отметка остаётся до
    // SizeChanged.
    if (end > 0)
        scrollPending_ = false;
}

void LogPage::OnSave(Object ^, RoutedEventArgs ^)
{
    if (wa::LogView *view = qx::unwrap<wa::LogView>(DataContext))
        view->requestSave();
}

void LogPage::OnClear(Object ^, RoutedEventArgs ^)
{
    if (wa::LogView *view = qx::unwrap<wa::LogView>(DataContext))
        view->clear();
}

void LogPage::OnRefresh(Object ^, RoutedEventArgs ^)
{
    if (wa::LogView *view = qx::unwrap<wa::LogView>(DataContext))
        view->refresh();
}
