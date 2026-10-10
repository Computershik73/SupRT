#include "pch.h"
#include "pages/PhotoPage.xaml.h"

#include "media/imageloader.h"
#include "pages/ChatPage.xaml.h"
#include "pages/VideoPage.xaml.h"
#include "platform/dialogs.h"
#include "platform/filepicking.h"
#include "platform/systemtray.h"

#include "log/log.h"
#include "mediaview.h"
#include "session.h"

using namespace WhatsApp;
using namespace Platform;
using namespace concurrency;
using namespace Windows::Storage;
using namespace Windows::System;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Input;
using namespace Windows::UI::Xaml::Interop;
using namespace Windows::UI::Xaml::Media;
using namespace Windows::UI::Xaml::Navigation;

namespace
{
    // Больше экрану показать негде, а память телефона не резиновая.
    const int kPhotoSide = 1600;
    const float kZoomed = 2.5f;

    // ui3: переход на страницу просмотра же (видео из просмотра, «назад» к
    // нему) - системная строка остаётся спрятанной.
    bool viewerPage(TypeName page)
    {
        return page.Name == TypeName(PhotoPage::typeid).Name || page.Name == TypeName(VideoPage::typeid).Name;
    }
}

PhotoPage::PhotoPage()
    : full_(false)
{
    InitializeComponent();
}

void PhotoPage::OnNavigatedTo(NavigationEventArgs ^e)
{
    Page::OnNavigatedTo(e);
    // ui3 (Sup: строка состояния спрятана, пока поверх просмотр).
    SystemTray::setViewerShown(true);
    wa::WaSession *s = App::session();
    // «чат\nid» - как в C#; ui1: «file\n<путь>» - один файл без чата.
    const QString parameter = qx::str(dynamic_cast<String ^>(e->Parameter));
    const int split = parameter.indexOf(QLatin1Char('\n'));
    if (s == nullptr || split <= 0)
        return;
    const bool file = parameter.left(split) == QLatin1String("file");
    wa::MediaView *view = file ? s->createMediaView(QString(), QString())
                               : s->createMediaView(parameter.left(split), parameter.mid(split + 1));
    WeakReference weak(this);
    QObject::connect(view, &wa::MediaView::photoReady, view, [weak]() {
        if (PhotoPage ^page = weak.Resolve<PhotoPage>())
            page->showPhoto();
    });
    // ui1: другое сообщение на экране - сначала его превью.
    QObject::connect(view, &wa::MediaView::shown, view, [weak]() {
        PhotoPage ^page = weak.Resolve<PhotoPage>();
        if (page == nullptr)
            return;
        page->full_ = false;
        page->Picture->Source = nullptr;
        page->resetZoom();
        page->showPreview();
    });
    QObject::connect(view, &wa::MediaView::itemChanged, view, [weak]() {
        PhotoPage ^page = weak.Resolve<PhotoPage>();
        if (page != nullptr && !page->full_ && page->Picture->Source == nullptr)
            page->showPreview();
    });
    DataContext = qx::wrap(view);
    Bar->DataContext = DataContext;
    if (file) {
        ShowInChatButton->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
        view->openFile(parameter.mid(split + 1));
    } else {
        view->openGallery();
    }
}

void PhotoPage::OnNavigatedFrom(NavigationEventArgs ^e)
{
    if (wa::MediaView *view = qx::unwrap<wa::MediaView>(DataContext)) {
        view->close();
        view->deleteLater();
    }
    Picture->Source = nullptr;
    SystemTray::setViewerShown(viewerPage(e->SourcePageType));     // ui3
    Page::OnNavigatedFrom(e);
}

void PhotoPage::OnZoomerSizeChanged(Object ^, SizeChangedEventArgs ^)
{
    fitPicture();
}

void PhotoPage::fitPicture()
{
    // По видимой части: Stretch="Uniform" тогда вписывает фотографию в экран
    // при увеличении 1, а щипок увеличивает уже её.
    Picture->Width = Zoomer->ActualWidth;
    Picture->Height = Zoomer->ActualHeight;
}

void PhotoPage::OnDoubleTapped(Object ^, DoubleTappedRoutedEventArgs ^)
{
    const float target = Zoomer->ZoomFactor > 1.1f ? 1.0f : kZoomed;
#if WINAPI_FAMILY == WINAPI_FAMILY_PHONE_APP
    // Как в C# для 8.1: ZoomToFactor (SDK советует ChangeView - на Windows 10
    // так и сделано ниже; на телефоне проверено только это).
#pragma warning(push)
#pragma warning(disable: 4973)
    Zoomer->ZoomToFactor(target);
#pragma warning(pop)
#else
    Zoomer->ChangeView(nullptr, nullptr, ref new Box<float>(target));
#endif
}

// ===== ui1 =====

void PhotoPage::resetZoom()
{
    if (Zoomer->ZoomFactor <= 1.01f)
        return;
#if WINAPI_FAMILY == WINAPI_FAMILY_PHONE_APP
#pragma warning(push)
#pragma warning(disable: 4973)
    Zoomer->ZoomToFactor(1.0f);
#pragma warning(pop)
#else
    Zoomer->ChangeView(nullptr, nullptr, ref new Box<float>(1.0f), true);
#endif
}

void PhotoPage::showPreview()
{
    // Sup: размытое превью, пока фото не разобрано.
    wa::MediaView *view = qx::unwrap<wa::MediaView>(DataContext);
    if (view == nullptr || view->thumb().isEmpty())
        return;
    QPointer<wa::MediaView> guard(view);
    const QString id = view->id();
    WeakReference weak(this);
    ImageLoader::fromBytes(view->thumb(), kPhotoSide, [weak, guard, id](ImageSource ^image) {
        PhotoPage ^page = weak.Resolve<PhotoPage>();
        if (page == nullptr || image == nullptr || !guard || guard->id() != id || page->full_)
            return;
        page->Picture->Source = image;
    });
}

void PhotoPage::showPhoto()
{
    wa::MediaView *view = qx::unwrap<wa::MediaView>(DataContext);
    if (view == nullptr)
        return;
    QPointer<wa::MediaView> guard(view);
    const QString id = view->id();
    WeakReference weak(this);
    ImageLoader::load(qx::str(view->path()), kPhotoSide, [guard, weak, id](ImageSource ^image) {
        PhotoPage ^page = weak.Resolve<PhotoPage>();
        // Шагнули дальше, пока разбиралось, - это уже не то.
        if (!guard || guard->id() != id)
            return;
        if (page != nullptr && image != nullptr) {
            page->full_ = true;
            page->Picture->Source = image;
        }
        guard->photoShown();
    });
}

void PhotoPage::OnPictureTapped(Object ^, TappedRoutedEventArgs ^)
{
    // Sup: нажатие прячет и показывает то, что поверх картинки.
    wa::MediaView *view = qx::unwrap<wa::MediaView>(DataContext);
    const bool shown = CaptionText->Visibility == Windows::UI::Xaml::Visibility::Visible;
    CaptionText->Visibility = shown ? Windows::UI::Xaml::Visibility::Collapsed : Windows::UI::Xaml::Visibility::Visible;
    Overlay->Visibility = shown || view == nullptr || !view->headerShown()
                        ? Windows::UI::Xaml::Visibility::Collapsed : Windows::UI::Xaml::Visibility::Visible;
}

void PhotoPage::OnWatchVideo(Object ^, RoutedEventArgs ^)
{
    wa::MediaView *view = qx::unwrap<wa::MediaView>(DataContext);
    if (view == nullptr || !view->videoShown())
        return;
    const QString back = view->backParameter();
    Windows::UI::Xaml::Controls::Frame ^frame = this->Frame;
    frame->Navigate(TypeName(VideoPage::typeid), qx::str(view->chat() + QLatin1Char('\n') + view->id()));
    // ui1: «назад» из видео - к нему же в просмотре, а не к фото, с которого
    // просмотр открыли: запись этой страницы в «назад» - с тем, что на экране
    // (страница при возврате строится заново по своему параметру).
    auto stack = frame->BackStack;
    if (!back.isEmpty() && stack->Size > 0) {
        PageStackEntry ^entry = stack->GetAt(stack->Size - 1);
        if (entry->SourcePageType.Name == TypeName(PhotoPage::typeid).Name)
            stack->SetAt(stack->Size - 1, ref new PageStackEntry(entry->SourcePageType, qx::str(back),
                                                                 entry->NavigationTransitionInfo));
    }
}

void PhotoPage::OnSave(Object ^, RoutedEventArgs ^)
{
    wa::MediaView *view = qx::unwrap<wa::MediaView>(DataContext);
    if (view == nullptr)
        return;
    if (view->path().isEmpty()) {
        Dialogs::show(QStringLiteral("Нечего сохранить"), QStringLiteral("Фотография ещё не скачалась."));
        return;
    }
    FilePicking::saveCopy(qx::str(view->path()), qx::str(view->saveName()), [](bool saved) {
        if (!saved)
            wa::Log::write(QStringLiteral("app"), QStringLiteral("фото не сохранено (отменили или не вышло)"));
    });
}

void PhotoPage::OnShowInChat(Object ^, RoutedEventArgs ^)
{
    wa::MediaView *view = qx::unwrap<wa::MediaView>(DataContext);
    if (view != nullptr && !view->chat().isEmpty())
        ChatPage::show(this->Frame, view->chat(), view->id());
}

void PhotoPage::OnOpenWith(Object ^, RoutedEventArgs ^)
{
    wa::MediaView *view = qx::unwrap<wa::MediaView>(DataContext);
    if (view == nullptr || view->path().isEmpty())
        return;
    try {
        create_task(StorageFile::GetFileFromPathAsync(qx::str(view->path()))).then([](StorageFile ^file) {
            LauncherOptions ^options = ref new LauncherOptions();
            options->DisplayApplicationPicker = true;
            return Launcher::LaunchFileAsync(file, options);
        }).then([](task<bool> launched) {
            try {
                launched.get();
            } catch (Exception ^e) {
                wa::Log::write(QStringLiteral("app"), QStringLiteral("открыть в приложении: ") + qx::str(e->Message));
            }
        });
    } catch (Exception ^e) {
        wa::Log::write(QStringLiteral("app"), QStringLiteral("открыть в приложении: ") + qx::str(e->Message));
    }
}
