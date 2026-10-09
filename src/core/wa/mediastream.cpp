#include "pch_qt.h"
#include "wa/mediastream.h"

#include "json/jsonread.h"
#include "log/log.h"
#include "wa/coreapi.h"
#include "wa/corecall.h"

namespace wa {
namespace {

// На уровне модуля: создаётся при загрузке, до первого потока (статические
// переменные функций MSVC 2013 не потокобезопасны).
QMutex g_laneMutex;
CallLane *g_lane = nullptr;
CallLane *g_closer = nullptr;

const int kStreamThreads = 2;

} // namespace

// ----- StreamSource -----

StreamSource::StreamSource(wa_stream *stream, quint64 size, const QString &mime)
    : reading_(false)
    , closing_(false)
    , closed_(stream == nullptr)
    , stream_(stream)
    , size_(size)
    , mime_(mime)
{
}

StreamSource::StreamSource(quint64 size, const QString &mime)
    : reading_(false)
    , closing_(false)
    , closed_(false)
    , stream_(nullptr)
    , size_(size)
    , mime_(mime)
{
}

StreamSource::~StreamSource()
{
    // Чтений уже нет (каждое держит источник): закрытие мгновенно. Здесь -
    // ядро напрямую: подделка теста (closeStream) к этому мигу уже разобрана.
    if (!closed_ && stream_)
        core().wa_stream_close(stream_);
}

int StreamSource::read(quint64 at, char *buffer, int count, QString *error)
{
    {
        QMutexLocker lock(&mutex_);
        // Ядро читает поток по одному; закрытие отпускает ждущих сразу.
        while (reading_ && !closing_)
            idle_.wait(&mutex_);
        if (closing_ || closed_)
            return 0;
        reading_ = true;
    }
    const int got = readStream(at, buffer, count, error);
    bool closeNow = false;
    {
        QMutexLocker lock(&mutex_);
        reading_ = false;
        // Пока читали, поток закрыли: закрыть в ядре теперь - наше дело.
        if (closing_ && !closed_) {
            closed_ = true;
            closeNow = true;
        }
        idle_.wakeOne();
    }
    if (closeNow)
        closeStream();
    return got;
}

void StreamSource::close()
{
    bool closeNow = false;
    {
        QMutexLocker lock(&mutex_);
        if (closing_)
            return;
        closing_ = true;
        // Чтение в ядре - закроет оно, вернувшись (см. read).
        if (!reading_ && !closed_) {
            closed_ = true;
            closeNow = true;
        }
        idle_.wakeAll();
    }
    if (closeNow)
        closeStream();
}

int StreamSource::readStream(quint64 at, char *buffer, int count, QString *error)
{
    if (!stream_)
        return 0;
    const int got = core().wa_stream_read(stream_, qint64(at), reinterpret_cast<unsigned char *>(buffer), count);
    if (got < 0 && error)
        *error = coreError();
    return got;
}

void StreamSource::closeStream()
{
    if (stream_)
        core().wa_stream_close(stream_);
    stream_ = nullptr;
}

bool StreamSource::isClosed() const
{
    QMutexLocker lock(&mutex_);
    return closing_ || closed_;
}

// ----- StreamReader -----

StreamReader::StreamReader(const std::shared_ptr<StreamSource> &source, quint64 position)
    : source_(source)
    , position_(position)
    , windowAt_(0)
{
}

quint64 StreamReader::position() const
{
    QMutexLocker lock(&mutex_);
    return position_;
}

void StreamReader::seek(quint64 position)
{
    QMutexLocker lock(&mutex_);
    position_ = position;
}

void StreamReader::drop()
{
    QMutexLocker lock(&mutex_);
    window_.clear();
}

QByteArray StreamReader::fromWindow(quint64 at, quint32 count) const
{
    if (window_.isEmpty())
        return QByteArray();
    const quint64 end = windowAt_ + quint64(window_.size());
    if (at < windowAt_ || at >= end)
        return QByteArray();
    const int offset = int(at - windowAt_);
    const int give = int(qMin(quint64(count), quint64(window_.size() - offset)));
    return window_.mid(offset, give);
}

QByteArray StreamReader::read(quint64 at, quint32 count, bool *failed)
{
    if (failed)
        *failed = false;
    if (!source_)
        return QByteArray();
    const quint64 size = source_->size();
    // Читать за концом нечего.
    if (at >= size)
        return QByteArray();
    const quint64 left = size - at;
    if (quint64(count) > left)
        count = quint32(left);
    if (count == 0)
        return QByteArray();

    {
        QMutexLocker lock(&mutex_);
        const QByteArray ready = fromWindow(at, count);
        if (!ready.isEmpty()) {
            position_ = at + quint64(ready.size());
            return ready;
        }
    }

    // Берём с запасом вперёд: дальше почти наверняка попросят продолжение,
    // и лишнее соединение не понадобится.
    quint64 block = qMax(quint64(count), quint64(kBlock));
    if (at + block > size)
        block = size - at;
    QByteArray piece(int(block), '\0');
    QString error;
    const int got = source_->read(at, piece.data(), int(block), &error);
    if (got <= 0) {
        if (got < 0 || !source_->isClosed()) {
            Log::write(QStringLiteral("mem"), QStringLiteral("поток: не дали кусок с ") + QString::number(at)
                       + QStringLiteral(": ") + error);
        }
        if (failed)
            *failed = true;
        return QByteArray();
    }
    piece.resize(got);

    QMutexLocker lock(&mutex_);
    window_ = piece;
    windowAt_ = at;
    const QByteArray ready = fromWindow(at, count);
    position_ = at + quint64(ready.size());
    return ready;
}

// ----- прочее -----

std::shared_ptr<StreamSource> streamSourceFrom(wa_stream *stream, const QByteArray &info)
{
    const QJsonObject o = json::parseObject(info);
    const qint64 size = json::num(o, "size");
    QString mime = json::str(o, "mime");
    if (mime.isEmpty())
        mime = QStringLiteral("video/mp4");
    return std::make_shared<StreamSource>(stream, size > 0 ? quint64(size) : 0, mime);
}

CallLane *streamLane()
{
    QMutexLocker lock(&g_laneMutex);
    if (!g_lane) {
        // До конца процесса: чтение может прийти и после ухода страницы.
        g_lane = new CallLane(QStringLiteral("wa-stream"), kStreamThreads);
        g_lane->start();
    }
    return g_lane;
}

void closeSource(const std::shared_ptr<StreamSource> &source)
{
    if (!source)
        return;
    CallLane *closer = nullptr;
    {
        QMutexLocker lock(&g_laneMutex);
        if (!g_closer) {
            // Тоже до конца процесса. Один поток: close() не ждёт ни сети, ни
            // чтений, так что закрытия друг друга не держат.
            g_closer = new CallLane(QStringLiteral("wa-stream-close"), 1);
            g_closer->start();
        }
        closer = g_closer;
    }
    std::shared_ptr<StreamSource> s = source;
    closer->post([s]() { s->close(); });
}

} // namespace wa
