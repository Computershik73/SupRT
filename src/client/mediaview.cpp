#include "pch_qt.h"
#include "mediaview.h"

#include "chatmediamodel.h"
#include "json/jsonread.h"
#include "log/log.h"
#include "text/formats.h"
#include "text/markup.h"
#include "text/names.h"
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
    , alive_(makeAliveFlag())
    , gallery_(nullptr)
    , itemAlive_(makeAliveFlag())
    , width_(0)
    , height_(0)
    , video_(false)
    , state_(NotLoaded)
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
    setState(Loading);      // ui1
    MediaView *self = this;
    client_->getMessage(chat_, id_, this, [self](const Reply &r) {
        if (!r.ok) {
            self->setCaption(QStringLiteral("Фотографию не получить: ") + r.error);
            self->setWaiting(false);
            self->setState(Failed);     // ui1
            return;
        }
        const QJsonObject m = r.object();
        if (!m.isEmpty())
            self->setCaption(text::plain(json::str(m, "text")));
        self->client_->downloadMedia(self->chat_, self->id_, self->alive_, self, [self](const Reply &d) {
            if (!d.ok || d.text().isEmpty()) {
                self->setCaption(QStringLiteral("Фотографию не получить: ") + d.error);
                self->setWaiting(false);
                self->setState(Failed);     // ui1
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
    if (!path_.isEmpty())
        setState(Done);     // ui1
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
                closeSource(source);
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
    client_->downloadMedia(chat_, id_, alive_, this, [self](const Reply &d) {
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
    alive_->storeRelease(0);
    itemAlive_->storeRelease(0);    // ui1: и то, что на экране, если ещё ждёт
    if (stream_) {
        // Не на потоке окна и не в очереди чтений: идущее чтение закроет поток
        // в ядре само, вернувшись, а ждущие отпускаются сразу.
        closeSource(stream_);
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

// ===== ui1: просмотр медиа чата (Sup MediaPage.qml) =====

void MediaView::openGallery()
{
    setWaiting(true);
    // Список фото и видео чата: страницы, пока открытое не среди них, потом
    // - до конца (счётчик «N из M»).
    gallery_ = new ChatMediaModel(client_, chat_, QStringLiteral("media"), this);
    connect(gallery_, &ChatMediaModel::pageLoaded, this, [this]() {
        if (gallery_->hasMore() && gallery_->indexOf(id_) >= 0)
            gallery_->loadAll();
        Q_EMIT itemChanged();   // шаги и счётчик
    });
    gallery_->loadUntil(id_);
    // Само открытое - сразу, не дожидаясь списка.
    MediaView *self = this;
    const QString id = id_;
    client_->getMessage(chat_, id_, this, [self, id](const Reply &r) {
        if (id != self->id_)
            return;     // уже шагнули дальше
        if (!r.ok) {
            self->setCaption(QStringLiteral("Фотографию не получить: ") + r.error);
            self->setWaiting(false);
            self->setState(Failed);
            return;
        }
        self->showMessage(r.object());
        self->downloadShown();
    });
}

void MediaView::openFile(const QString &path)
{
    // Один файл без чата: ни шагов, ни подписи.
    chat_.clear();
    path_ = path;
    setState(Done);
    Q_EMIT itemChanged();
    Q_EMIT photoReady();
}

void MediaView::showMessage(const QJsonObject &m)
{
    if (m.isEmpty())
        return;
    const MediaItem item = MediaItem::fromJson(m);
    setCaption(text::plain(item.text));
    who_ = item.who();
    stamp_ = text::stamp(item.ts);
    thumb_ = item.thumb;
    width_ = item.width;
    height_ = item.height;
    video_ = item.isVideo();
    Q_EMIT itemChanged();
}

QString MediaView::counter() const
{
    // Sup: «N of M» - старейшее первое; пока список не дочитан - не врём.
    if (!gallery_ || gallery_->hasMore() || gallery_->loading())
        return QString();
    const int index = gallery_->indexOf(id_);
    const int count = gallery_->count();
    if (index < 0 || count < 2)
        return QString();
    return QString::number(count - index) + QStringLiteral(" из ") + QString::number(count);
}

bool MediaView::canStepOlder() const
{
    if (!gallery_)
        return false;
    const int index = gallery_->indexOf(id_);
    return index >= 0 && index + 1 < gallery_->count();
}

bool MediaView::canStepNewer() const
{
    return gallery_ && gallery_->indexOf(id_) > 0;
}

QString MediaView::stateGlyph() const
{
    // Segoe UI Symbol: E118 - скачать, E117 - повторить (Sup: down / refresh).
    if (video_)
        return QString();
    if (state_ == Failed)
        return QString(QChar(0xE117));
    if (state_ == NotLoaded)
        return QString(QChar(0xE118));
    return QString();
}

QString MediaView::stateText() const
{
    if (video_)
        return QString();
    return state_ == Failed ? QStringLiteral("повторить") : state_ == NotLoaded ? QStringLiteral("скачать") : QString();
}

QString MediaView::saveName() const
{
    const int dot = path_.lastIndexOf(QLatin1Char('.'));
    const QString ext = dot >= 0 ? path_.mid(dot) : QStringLiteral(".jpg");
    const MediaItem *item = gallery_ ? gallery_->find(id_) : nullptr;
    const qint64 ts = item ? item->ts : 0;
    const QString when = ts > 0 ? text::fromUnix(ts).toString(QStringLiteral("yyyy-MM-dd HH.mm.ss")) : QString();
    return QStringLiteral("WhatsApp ") + (when.isEmpty() ? id_ : when) + ext;
}

void MediaView::stepOlder()
{
    step(1);
}

void MediaView::stepNewer()
{
    step(-1);
}

void MediaView::step(int by)
{
    // Sup step(): список от новых к старым - «старше» это +1.
    if (!gallery_ || closed_)
        return;
    const int next = gallery_->indexOf(id_) + by;
    if (next < 0 || next >= gallery_->count())
        return;
    show(next);
    // Ближе пяти к концу - следующая страница (если вдруг не дочитано).
    if (next + 5 >= gallery_->count())
        gallery_->loadMore();
}

void MediaView::show(int index)
{
    const MediaItem &item = gallery_->at(index);
    // Прежнее, если ещё ждало очереди, - не нужно.
    itemAlive_->storeRelease(0);
    itemAlive_ = makeAliveFlag();
    id_ = item.id;
    path_.clear();
    setStatus(QString());
    setCaption(text::plain(item.text));
    who_ = item.who();
    stamp_ = text::stamp(item.ts);
    thumb_ = item.thumb;
    width_ = item.width;
    height_ = item.height;
    video_ = item.isVideo();
    setState(NotLoaded);
    Q_EMIT itemChanged();
    Q_EMIT shown();
    if (video_) {
        // Видео смотрит VideoPage (поток); здесь - превью и «смотреть».
        setWaiting(false);
        return;
    }
    setWaiting(true);
    downloadShown();
}

void MediaView::downloadShown()
{
    if (video_) {
        setWaiting(false);
        return;
    }
    setState(Loading);
    setWaiting(true);
    MediaView *self = this;
    const QString id = id_;
    client_->downloadMedia(chat_, id_, itemAlive_, this, [self, id](const Reply &d) {
        if (id != self->id_)
            return;     // ответ для того, что уже ушло с экрана
        if (!d.ok || d.text().isEmpty()) {
            self->setCaption(QStringLiteral("Фотографию не получить: ") + d.error);
            self->setWaiting(false);
            self->setState(Failed);
            if (self->gallery_)
                self->gallery_->setFailed(id, true);
            return;
        }
        self->path_ = d.text();
        if (self->gallery_)
            self->gallery_->setMediaPath(id, self->path_);
        Q_EMIT self->photoReady();
    });
}

void MediaView::retry()
{
    if (closed_ || video_ || chat_.isEmpty() || state_ == Loading || state_ == Done)
        return;
    // Подпись - снова из сообщения (вместо текста неудачи).
    const MediaItem *item = gallery_ ? gallery_->find(id_) : nullptr;
    setCaption(item ? text::plain(item->text) : QString());
    downloadShown();
}

void MediaView::setState(int value)
{
    if (value == state_)
        return;
    state_ = value;
    Q_EMIT stateChanged();
}

} // namespace wa
