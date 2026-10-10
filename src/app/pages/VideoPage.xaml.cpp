#include "pch.h"
#include "pages/VideoPage.xaml.h"

#include "media/remotestream.h"
#include "pages/PhotoPage.xaml.h"
#include "platform/systemtray.h"

#include "mediaview.h"
#include "session.h"
#include "text/formats.h"
#include "wa/mediastream.h"

using namespace WhatsApp;
using namespace Platform;
using namespace concurrency;
using namespace Windows::Foundation;
using namespace Windows::Storage;
using namespace Windows::Storage::Streams;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Controls::Primitives;
using namespace Windows::UI::Xaml::Input;
using namespace Windows::UI::Xaml::Interop;
using namespace Windows::UI::Xaml::Media;
using namespace Windows::UI::Xaml::Navigation;

namespace
{
    const long long kTickerTicks = 500 * 10000;     // 500 мс в единицах TimeSpan
    const double kTicksPerSecond = 10000000.0;

    String ^pauseText()
    {
        return ref new String(L"❚❚");     // ❚❚
    }

    String ^playText()
    {
        return ref new String(L"▶");           // ▶
    }

    // Длина ролика уже известна (не Automatic).
    bool hasLength(Duration d)
    {
        return DurationHelper::GetHasTimeSpan(d);
    }

    double secondsOf(Duration d)
    {
        return hasLength(d) ? d.TimeSpan.Duration / kTicksPerSecond : 0.0;
    }

    // ui3: «назад» к просмотру (или снова видео) - системная строка остаётся
    // спрятанной.
    bool viewerPage(TypeName page)
    {
        return page.Name == TypeName(PhotoPage::typeid).Name || page.Name == TypeName(VideoPage::typeid).Name;
    }
}

VideoPage::VideoPage()
    : seeking_(false)
    , left_(false)
{
    InitializeComponent();
}

wa::MediaView *VideoPage::view()
{
    return qx::unwrap<wa::MediaView>(DataContext);
}

void VideoPage::OnNavigatedTo(NavigationEventArgs ^e)
{
    Page::OnNavigatedTo(e);
    left_ = false;
    // ui3 (Sup: строка состояния спрятана, пока поверх просмотр).
    SystemTray::setViewerShown(true);
    wa::WaSession *s = App::session();
    // «чат\nid» - как в C#.
    const QString parameter = qx::str(dynamic_cast<String ^>(e->Parameter));
    const int split = parameter.indexOf(QLatin1Char('\n'));
    if (s == nullptr || split <= 0)
        return;
    wa::MediaView *media = s->createMediaView(parameter.left(split), parameter.mid(split + 1));
    WeakReference weak(this);
    QObject::connect(media, &wa::MediaView::videoReady, media, [weak]() {
        if (VideoPage ^page = weak.Resolve<VideoPage>())
            page->startPlayer();
    });
    DataContext = qx::wrap(media);
    media->openVideo();

    ticker_ = ref new DispatcherTimer();
    TimeSpan interval;
    interval.Duration = kTickerTicks;
    ticker_->Interval = interval;
    ticker_->Tick += ref new EventHandler<Object ^>([weak](Object ^, Object ^) {
        if (VideoPage ^page = weak.Resolve<VideoPage>())
            page->showPosition();
    });
    ticker_->Start();
}

void VideoPage::OnNavigatedFrom(NavigationEventArgs ^e)
{
    left_ = true;
    if (ticker_ != nullptr)
        ticker_->Stop();
    Player->Stop();
    Player->Source = nullptr;
    if (wa::MediaView *media = view()) {
        media->close();
        media->deleteLater();
    }
    SystemTray::setViewerShown(viewerPage(e->SourcePageType));     // ui3
    Page::OnNavigatedFrom(e);
}

void VideoPage::startPlayer()
{
    wa::MediaView *media = view();
    if (media == nullptr || left_)
        return;
    Player->IsLooping = media->looping();
    // ui1 (Sup MediaPage: GIF - по кругу, без звука и без кнопок
    // проигрывателя): у GIF «играть» и ползунок ничего не значат.
    Player->IsMuted = media->looping();
    if (media->looping())
        Controls->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
    const std::shared_ptr<wa::StreamSource> stream = media->stream();
    if (stream) {
        const QString mime = stream->mime().isEmpty() ? QStringLiteral("video/mp4") : stream->mime();
        try {
            Player->SetSource(RemoteStream::create(stream), qx::str(mime));
        } catch (Exception ^e) {
            media->playerFailed(qx::str(e->Message));
        }
        return;
    }
    if (!media->path().isEmpty())
        openFile(media->path());
}

void VideoPage::openFile(const QString &path)
{
    task<StorageFile ^> open;
    try {
        open = create_task(StorageFile::GetFileFromPathAsync(qx::str(path)));
    } catch (Exception ^e) {
        if (wa::MediaView *media = view())
            media->fileFailed(qx::str(e->Message));
        return;
    }
    WeakReference weak(this);
    std::shared_ptr<String ^> type = std::make_shared<String ^>(nullptr);
    open.then([type](StorageFile ^file) {
        *type = file->ContentType;
        return file->OpenAsync(FileAccessMode::Read);
    }).then([weak, type](task<IRandomAccessStream ^> opened) {
        VideoPage ^page = weak.Resolve<VideoPage>();
        if (page == nullptr || page->left_)
            return;
        try {
            IRandomAccessStream ^stream = opened.get();
            page->Player->SetSource(stream, *type);
        } catch (Exception ^e) {
            if (wa::MediaView *media = page->view())
                media->fileFailed(qx::str(e->Message));
        }
    }, task_continuation_context::use_current());
}

void VideoPage::OnOpened(Object ^, RoutedEventArgs ^)
{
    if (wa::MediaView *media = view())
        media->playerOpened();
    Position->Maximum = qMax(1.0, secondsOf(Player->NaturalDuration));
}

void VideoPage::OnStateChanged(Object ^, RoutedEventArgs ^)
{
    const MediaElementState state = Player->CurrentState;
    const bool buffering = state == MediaElementState::Buffering || state == MediaElementState::Opening;
    if (wa::MediaView *media = view())
        media->playerBuffering(buffering);
    PlayButton->Content = state == MediaElementState::Playing ? pauseText() : playText();
}

void VideoPage::OnFailed(Object ^, ExceptionRoutedEventArgs ^e)
{
    if (wa::MediaView *media = view())
        media->playerFailed(qx::str(e->ErrorMessage));
}

void VideoPage::OnEnded(Object ^, RoutedEventArgs ^)
{
    PlayButton->Content = playText();
}

void VideoPage::showPosition()
{
    const Duration length = Player->NaturalDuration;
    if (!hasLength(length))
        return;
    const double position = Player->Position.Duration / kTicksPerSecond;
    seeking_ = true;
    Position->Value = position;
    seeking_ = false;
    TimeText->Text = qx::str(wa::text::duration(qint64(position)) + QStringLiteral(" / ")
                             + wa::text::duration(qint64(secondsOf(length))));
}

void VideoPage::OnSeek(Object ^, RangeBaseValueChangedEventArgs ^e)
{
    if (seeking_ || !Player->CanSeek)
        return;
    TimeSpan to;
    to.Duration = static_cast<long long>(e->NewValue * kTicksPerSecond);
    Player->Position = to;
}

void VideoPage::OnPlayPause(Object ^, RoutedEventArgs ^)
{
    if (Player->CurrentState == MediaElementState::Playing)
        Player->Pause();
    else
        Player->Play();
}

void VideoPage::OnVideoTapped(Object ^, TappedRoutedEventArgs ^)
{
    // ui1: у GIF кнопок нет вовсе.
    wa::MediaView *media = view();
    if (media != nullptr && media->looping())
        return;
    Controls->Visibility = Controls->Visibility == Windows::UI::Xaml::Visibility::Visible
                         ? Windows::UI::Xaml::Visibility::Collapsed
                         : Windows::UI::Xaml::Visibility::Visible;
}
