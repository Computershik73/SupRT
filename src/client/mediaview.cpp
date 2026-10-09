#include "pch_qt.h"
#include "mediaview.h"

#include "json/jsonread.h"
#include "log/log.h"
#include "text/markup.h"
#include "wa/corecall.h"
#include "wa/mediastream.h"
#include "wa/waclient.h"

namespace wa {

MediaView::MediaView(WaClient *client, const QString &chat, const QString &id, QObject *parent)
    : QObject(parent)
    , client_(client)
    , chat_(chat)
    , id_(id)
    , waiting_(true)
    , looping_(false)
    , closed_(false)
{
}

MediaView::~MediaView()
{
    close();
}

// ----- фото -----

void MediaView::openPhoto()
{
    setWaiting(true);
    MediaView *self = this;
    client_->getMessage(chat_, id_, this, [self](const Reply &r) {
        if (!r.ok) {
            self->setCaption(QStringLiteral("Фотографию не получить: ") + r.error);
            self->setWaiting(false);
            return;
        }
        const QJsonObject m = r.object();
        if (!m.isEmpty())
            self->setCaption(text::plain(json::str(m, "text")));
        self->client_->downloadMedia(self->chat_, self->id_, self, [self](const Reply &d) {
            if (!d.ok || d.text().isEmpty()) {
                self->setCaption(QStringLiteral("Фотографию не получить: ") + d.error);
                self->setWaiting(false);
                return;
            }
            self->path_ = d.text();
            Q_EMIT self->photoReady();
        });
    });
}

void MediaView::photoShown()
{
    setWaiting(false);
}

// ----- видео -----

void MediaView::openVideo()
{
    setWaiting(true);
    MediaView *self = this;
    client_->getMessage(chat_, id_, this, [self](const Reply &r) {
        if (!r.ok) {
            self->setStatus(QStringLiteral("Видео не открыть: ") + r.error);
            self->setWaiting(false);
            return;
        }
        self->looping_ = json::str(r.object(), "kind") == QLatin1String("gif");
        self->client_->openStream(self->chat_, self->id_, self,
                                  [self](const std::shared_ptr<StreamSource> &source, const QString &error) {
            if (!source) {
                Log::write(QStringLiteral("mem"), QStringLiteral("поток не открыть: ") + error);
                self->downloadVideo();
                return;
            }
            Log::write(QStringLiteral("mem"), QStringLiteral("поток открыт: %1 байт, %2")
                       .arg(source->size()).arg(source->mime()));
            if (self->closed_ || source->size() == 0) {
                // Размер неизвестен - кусками не прочитать.
                std::shared_ptr<StreamSource> s = source;
                streamLane()->post([s]() { s->close(); });
                if (!self->closed_)
                    self->downloadVideo();
                return;
            }
            self->stream_ = source;
            Q_EMIT self->videoReady();
        });
    });
}

void MediaView::downloadVideo()
{
    if (closed_)
        return;
    setStatus(QStringLiteral("Загрузка видео…"));
    MediaView *self = this;
    client_->downloadMedia(chat_, id_, this, [self](const Reply &d) {
        if (!d.ok || d.text().isEmpty()) {
            self->setStatus(QStringLiteral("Видео не открыть: ") + d.error);
            self->setWaiting(false);
            return;
        }
        self->path_ = d.text();
        Q_EMIT self->videoReady();
    });
}

void MediaView::playerBuffering(bool buffering)
{
    setWaiting(buffering);
}

void MediaView::playerOpened()
{
    setStatus(QString());
    setWaiting(false);
}

void MediaView::playerFailed(const QString &error)
{
    Log::write(QStringLiteral("mem"), QStringLiteral("видео: ") + error);
    setStatus(QStringLiteral("Видео не воспроизводится: ") + error);
    setWaiting(false);
}

void MediaView::fileFailed(const QString &error)
{
    setStatus(QStringLiteral("Видео не открыть: ") + error);
    setWaiting(false);
}

void MediaView::close()
{
    if (closed_)
        return;
    closed_ = true;
    if (stream_) {
        // Закрытие ждёт идущего чтения - не на потоке окна.
        std::shared_ptr<StreamSource> s = stream_;
        streamLane()->post([s]() { s->close(); });
        stream_.reset();
    }
}

// ----- свойства -----

void MediaView::setCaption(const QString &value)
{
    if (caption_ == value)
        return;
    caption_ = value;
    Q_EMIT captionChanged();
}

void MediaView::setStatus(const QString &value)
{
    if (status_ == value)
        return;
    status_ = value;
    Q_EMIT statusChanged();
}

void MediaView::setWaiting(bool value)
{
    if (waiting_ == value)
        return;
    waiting_ = value;
    Q_EMIT waitingChanged();
}

} // namespace wa
