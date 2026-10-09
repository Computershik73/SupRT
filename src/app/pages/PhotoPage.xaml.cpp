#include "pch.h"
#include "pages/PhotoPage.xaml.h"

#include "media/imageloader.h"

#include "mediaview.h"
#include "session.h"

using namespace WhatsApp;
using namespace Platform;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Input;
using namespace Windows::UI::Xaml::Media;
using namespace Windows::UI::Xaml::Navigation;

namespace
{
    // Больше экрану показать негде, а память телефона не резиновая.
    const int kPhotoSide = 1600;
    const float kZoomed = 2.5f;
}

PhotoPage::PhotoPage()
{
    InitializeComponent();
}

void PhotoPage::OnNavigatedTo(NavigationEventArgs ^e)
{
    Page::OnNavigatedTo(e);
    wa::WaSession *s = App::session();
    // «чат\nid» - как в C#.
    const QString parameter = qx::str(dynamic_cast<String ^>(e->Parameter));
    const int split = parameter.indexOf(QLatin1Char('\n'));
    if (s == nullptr || split <= 0)
        return;
    wa::MediaView *view = s->createMediaView(parameter.left(split), parameter.mid(split + 1));
    WeakReference weak(this);
    QObject::connect(view, &wa::MediaView::photoReady, view, [view, weak]() {
        QPointer<wa::MediaView> guard(view);
        ImageLoader::load(qx::str(view->path()), kPhotoSide, [guard, weak](ImageSource ^image) {
            if (PhotoPage ^page = weak.Resolve<PhotoPage>())
                page->Picture->Source = image;
            if (guard)
                guard->photoShown();
        });
    });
    DataContext = qx::wrap(view);
    view->openPhoto();
}

void PhotoPage::OnNavigatedFrom(NavigationEventArgs ^e)
{
    if (wa::MediaView *view = qx::unwrap<wa::MediaView>(DataContext)) {
        view->close();
        view->deleteLater();
    }
    Picture->Source = nullptr;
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
