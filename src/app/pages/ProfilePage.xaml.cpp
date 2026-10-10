#include "pch.h"
#include "pages/ProfilePage.xaml.h"

#include <QtCore/QFile>
#include <QtCore/QPointer>

#include "pages/PhotoPage.xaml.h"
#include "platform/dialogs.h"
#include "platform/filepicking.h"
#include "platform/outboxfiles.h"

#include "profileview.h"
#include "session.h"

using namespace WhatsApp;
using namespace Platform;
using namespace Windows::Storage;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Input;
using namespace Windows::UI::Xaml::Interop;
using namespace Windows::UI::Xaml::Navigation;

namespace
{
    MenuFlyoutItem ^menuItem(const QString &text, const std::function<void ()> &action)
    {
        MenuFlyoutItem ^item = ref new MenuFlyoutItem();
        item->Text = qx::str(text);
        item->Click += ref new RoutedEventHandler([action](Object ^, RoutedEventArgs ^) { action(); });
        return item;
    }
}

ProfilePage::ProfilePage()
{
    InitializeComponent();
}

void ProfilePage::OnNavigatedTo(NavigationEventArgs ^e)
{
    Page::OnNavigatedTo(e);
    wa::WaSession *s = App::session();
    if (s == nullptr)
        return;
    wa::ProfileView *view = s->createProfileView();
    QObject::connect(view, &wa::ProfileView::alert, view, [](const QString &title, const QString &text) {
        Dialogs::show(title, text);
    });
    DataContext = qx::wrap(view);
    Bar->DataContext = DataContext;
}

void ProfilePage::OnNavigatedFrom(NavigationEventArgs ^e)
{
    if (QObject *view = qx::unwrap(DataContext))
        view->deleteLater();
    Page::OnNavigatedFrom(e);
}

void ProfilePage::OnPhotoTapped(Object ^, TappedRoutedEventArgs ^)
{
    showPhotoMenu(PhotoBox);
}

void ProfilePage::OnPhotoClick(Object ^sender, RoutedEventArgs ^)
{
    FrameworkElement ^anchor = dynamic_cast<FrameworkElement ^>(sender);
    showPhotoMenu(anchor != nullptr ? anchor : static_cast<FrameworkElement ^>(PhotoBox));
}

void ProfilePage::showPhotoMenu(FrameworkElement ^anchor)
{
    wa::ProfileView *view = qx::unwrap<wa::ProfileView>(DataContext);
    if (view == nullptr || anchor == nullptr || view->busy())
        return;
    WeakReference weak(this);
    MenuFlyout ^menu = ref new MenuFlyout();
    menu->Items->Append(menuItem(QStringLiteral("изменить фото"), [weak]() {
        if (ProfilePage ^page = weak.Resolve<ProfilePage>())
            page->pickPhoto();
    }));
    if (view->hasPhoto()) {
        const QString photo = view->photo();
        menu->Items->Append(menuItem(QStringLiteral("посмотреть"), [weak, photo]() {
            // PhotoPage в режиме одного файла (как большая аватарка в сведениях).
            if (ProfilePage ^page = weak.Resolve<ProfilePage>())
                page->Frame->Navigate(TypeName(PhotoPage::typeid), qx::str(QStringLiteral("file\n") + photo));
        }));
        menu->Items->Append(menuItem(QStringLiteral("удалить фото"), [weak]() {
            Dialogs::confirm(QStringLiteral("Удалить фото профиля? Его перестанут видеть все."),
                             QStringLiteral("удалить"), [weak]() {
                ProfilePage ^page = weak.Resolve<ProfilePage>();
                wa::ProfileView *v = page != nullptr ? qx::unwrap<wa::ProfileView>(page->DataContext) : nullptr;
                if (v != nullptr)
                    v->removePhoto();
            });
        }));
    }
    menu->ShowAt(anchor);
}

void ProfilePage::pickPhoto()
{
    // На 8.1 выбор уводит приложение с экрана, а выбранное приходит новой
    // активацией: страница к тому времени может уйти - фасад держится
    // указателем Qt, и копия без него удаляется.
    wa::ProfileView *view = qx::unwrap<wa::ProfileView>(DataContext);
    if (view == nullptr)
        return;
    QPointer<wa::ProfileView> guard(view);
    FilePicking::pickStill([guard](StorageFile ^file) {
        if (file == nullptr || !guard)
            return;
        Outbox::copy(file, [guard](const QString &path, const QString &error) {
            if (!guard) {
                if (!path.isEmpty())
                    QFile::remove(path);
                return;
            }
            if (path.isEmpty()) {
                Dialogs::show(QStringLiteral("Фото не сменилось"), error);
                return;
            }
            guard->setPhoto(path);
        });
    });
}
