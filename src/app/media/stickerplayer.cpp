#include "pch.h"
#include "media/stickerplayer.h"

#include <QtCore/QElapsedTimer>

#include <robuffer.h>

#include <algorithm>
#include <deque>
#include <exception>
#include <vector>

#include "media/bitmap.h"
#include "media/imageloader.h"

#include "media/lovit.h"
#include "media/webp.h"

using namespace Platform;
using namespace concurrency;
using namespace Windows::Foundation;
using namespace Windows::Storage;
using namespace Windows::Storage::Streams;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Media;
using namespace Windows::UI::Xaml::Media::Imaging;

namespace WhatsApp {
namespace {

struct Request {
    QString path;
    bool lottie;
    QString key;
    bool animate;
    StickerPlayer::Opened done;

    Request() : lottie(false), animate(false) {}
};

// Что вышло на рабочем потоке. Через task<> - копией указателя: источник
// кадров не копируется.
struct Loaded {
    std::unique_ptr<wa::media::StickerFrames> frames;
    wa::media::Pixels still;    // неподвижный WebP
    QByteArray other;           // не WebP (PNG, JPEG) - системным разбором
};

struct State {
    std::vector<StickerHandle> playing;
    DispatcherTimer ^timer;
    std::deque<Request> queue;
    bool busy;

    State() : busy(false) {}
};

// В куче и навсегда: статические деструкторы на WP8.1 не выполняются.
State *g_state = new State();

qint64 nowMs()
{
    QElapsedTimer clock;
    clock.start();
    return clock.msecsSinceReference();
}

void next();

void finish(const Request &r, ImageSource ^picture, const StickerHandle &clip)
{
    g_state->busy = false;
    if (r.done)
        r.done(picture, clip);
    else if (clip)
        StickerPlayer::stop(clip);
    next();
}

QByteArray bytesOf(IBuffer ^buffer)
{
    IBufferByteAccess *access = nullptr;
    if (buffer == nullptr || FAILED(reinterpret_cast<IUnknown *>(buffer)->QueryInterface(
                                 __uuidof(IBufferByteAccess), reinterpret_cast<void **>(&access))))
        return QByteArray();
    byte *bytes = nullptr;
    QByteArray copy;
    if (SUCCEEDED(access->Buffer(&bytes)) && bytes != nullptr)
        copy = QByteArray(reinterpret_cast<const char *>(bytes), int(buffer->Length));
    access->Release();
    return copy;
}

// Рабочий поток: движение, неподвижный кадр или «не вышло».
std::shared_ptr<Loaded> load(const QByteArray &data, bool isLottie, const QString &key, bool animate,
                             const wa::media::WebPApi *webp, const wa::media::LottieApi *lottie)
{
    std::shared_ptr<Loaded> out = std::make_shared<Loaded>();
    if (data.isEmpty())
        return out;
    // Движение - только если включено в настройках: на слабом телефоне
    // десяток кружащихся стикеров заметно греет его.
    if (animate) {
        const qint64 now = nowMs();
        if (isLottie)
            out->frames.reset(wa::media::LottieFrames::open(lottie, data, key, StickerPlayer::kSide, now));
        else
            out->frames.reset(wa::media::AnimatedWebP::open(webp, data, StickerPlayer::kSide, now));
        if (out->frames)
            return out;
    }
    if (isLottie)
        return out;     // остаётся превью
    if (wa::media::isWebP(data))
        out->still = wa::media::decodeWebP(webp, data, StickerPlayer::kSide);
    else
        out->other = data;
    return out;
}

void shown(const Request &r, const std::shared_ptr<Loaded> &l)
{
    if (l && l->frames) {
        StickerHandle clip = std::make_shared<StickerClip>();
        const int w = l->frames->width();
        const int h = l->frames->height();
        try {
            clip->bitmap = ref new WriteableBitmap(w, h);
        } catch (Exception ^) {
            // Поверхности не нашлось памяти - стикер остаётся превью.
            finish(r, nullptr, StickerHandle());
            return;
        }
        if (!Bitmaps::fill(clip->bitmap, l->frames->pixels())) {
            finish(r, nullptr, StickerHandle());
            return;
        }
        clip->frames = std::move(l->frames);
        finish(r, clip->bitmap, clip);
        return;
    }
    if (l && !l->still.isNull()) {
        ImageSource ^still = nullptr;
        try {
            still = Bitmaps::fromPixels(l->still);
        } catch (Exception ^) {
            still = nullptr;
        }
        finish(r, still, StickerHandle());
        return;
    }
    if (l && !l->other.isEmpty()) {
        // Своя очередь уже свободна; картинку разберёт ImageLoader в своей.
        StickerPlayer::Opened done = r.done;
        g_state->busy = false;
        ImageLoader::fromBytes(l->other, StickerPlayer::kSide, [done](ImageSource ^picture) {
            if (done)
                done(picture, StickerHandle());
        });
        next();
        return;
    }
    finish(r, nullptr, StickerHandle());
}

void next()
{
    State &st = *g_state;
    if (st.busy || st.queue.empty())
        return;
    const Request r = st.queue.front();
    st.queue.pop_front();
    st.busy = true;

    // Таблицы библиотек - здесь, на потоке окна: отказ загрузки ляжет в
    // журнал один раз, а рабочий поток получит готовое.
    const wa::media::WebPApi *webp = wa::media::webpApi();
    const wa::media::LottieApi *lottie = r.lottie && r.animate ? wa::media::lottieApi() : nullptr;

    task<StorageFile ^> open;
    try {
        open = create_task(StorageFile::GetFileFromPathAsync(qx::str(r.path)));
    } catch (Exception ^) {
        finish(r, nullptr, StickerHandle());
        return;
    }
    open.then([](StorageFile ^file) {
        return FileIO::ReadBufferAsync(file);
    }).then([r, webp, lottie](task<IBuffer ^> read) {
        QByteArray data;
        try {
            data = bytesOf(read.get());
        } catch (Exception ^) {
            finish(r, nullptr, StickerHandle());    // файла нет или не прочитать
            return;
        }
        // Рабочему потоку - только данные: обработчики потока окна
        // (r.done) туда не уходят и там не освобождаются.
        const bool isLottie = r.lottie;
        const bool animate = r.animate;
        const QString key = r.key;
        // Продолжение - от задачи: и сорвавшийся разбор (нет памяти) отвечает,
        // а очередь стикеров не встаёт.
        create_task([data, isLottie, key, animate, webp, lottie]() {
            return load(data, isLottie, key, animate, webp, lottie);
        }).then([r](task<std::shared_ptr<Loaded> > loading) {
            std::shared_ptr<Loaded> l;
            try {
                l = loading.get();
            } catch (Exception ^) {
                l.reset();
            } catch (const std::exception &) {
                l.reset();
            }
            shown(r, l);
        }, task_continuation_context::use_current());
    }, task_continuation_context::use_current());
}

void tick()
{
    State &st = *g_state;
    const qint64 now = nowMs();
    const std::vector<StickerHandle> playing = st.playing;
    for (size_t i = 0; i < playing.size(); ++i) {
        const StickerHandle &clip = playing[i];
        if (!clip->playing || !clip->frames)
            continue;
        const wa::media::StickerFrames::Step step = clip->frames->advance(now);
        if (step == wa::media::StickerFrames::Failed)
            StickerPlayer::stop(clip);      // сорвалось - остаётся последний кадр
        else if (step == wa::media::StickerFrames::Changed)
            Bitmaps::fill(clip->bitmap, clip->frames->pixels());
    }
}

} // namespace

void StickerPlayer::open(const QString &path, bool lottie, const QString &key, bool animate, const Opened &done)
{
    if (path.isEmpty()) {
        if (done)
            done(nullptr, StickerHandle());
        return;
    }
    Request r;
    r.path = path;
    r.lottie = lottie;
    r.key = key;
    r.animate = animate;
    r.done = done;
    g_state->queue.push_back(r);
    next();
}

void StickerPlayer::play(const StickerHandle &clip)
{
    State &st = *g_state;
    if (!clip || !clip->frames)
        return;
    if (std::find(st.playing.begin(), st.playing.end(), clip) != st.playing.end())
        return;
    clip->playing = true;
    st.playing.push_back(clip);
    if (st.timer == nullptr) {
        st.timer = ref new DispatcherTimer();
        TimeSpan interval;
        interval.Duration = kTickMs * 10000LL;
        st.timer->Interval = interval;
        st.timer->Tick += ref new EventHandler<Object ^>([](Object ^, Object ^) { tick(); });
    }
    if (!st.timer->IsEnabled)
        st.timer->Start();
}

void StickerPlayer::stop(const StickerHandle &clip)
{
    State &st = *g_state;
    if (!clip)
        return;
    clip->playing = false;
    std::vector<StickerHandle>::iterator it = std::find(st.playing.begin(), st.playing.end(), clip);
    if (it != st.playing.end())
        st.playing.erase(it);
    // Остановленный освобождается сразу (поверхность с последним кадром
    // остаётся у картинки).
    clip->frames.reset();
    if (st.playing.empty() && st.timer != nullptr)
        st.timer->Stop();
}

void StickerPlayer::stopAll()
{
    // Ещё не открытые - тоже: их пузырей больше нет.
    g_state->queue.clear();
    const std::vector<StickerHandle> playing = g_state->playing;
    for (size_t i = 0; i < playing.size(); ++i)
        stop(playing[i]);
}

int StickerPlayer::playingCount()
{
    return int(g_state->playing.size());
}

} // namespace WhatsApp
