#include "pch_qt.h"
#include "media/stickeranim.h"

#include "log/log.h"
#include "media/lovit.h"
#include "media/webp.h"

#include <new>

namespace wa { namespace media {
namespace {

void note(const QString &text)
{
    Log::write(QStringLiteral("chat"), text);
}

QString hex8(unsigned long code)
{
    return QStringLiteral("%1").arg(qulonglong(code), 8, 16, QLatin1Char('0')).toUpper();
}

} // namespace

// ----- общее -----

StickerFrames::StickerFrames(int width, int height)
    : width_(width)
    , height_(height)
    , pixels_(width * height * 4, '\0')
{
}

int lottieFrameMs(int rate)
{
    // Частота приходит умноженной на сто, чтобы не терять дробную часть.
    int ms = rate > 0 ? int(100000.0 / rate) : int(LottieFrames::kDefaultFrameMs);
    // Нижнего предела нет (см. заголовок): только не ноль.
    if (ms < 1)
        ms = 1;
    return ms;
}

int lottieFrameAt(qint64 passedMs, int frameMs, int frames)
{
    if (passedMs < 0 || frameMs <= 0)
        return 0;
    qint64 frame = passedMs / frameMs;
    if (frames > 0)
        frame %= frames;
    return int(frame);
}

qint64 nextWebPDue(qint64 due, bool first, qint64 nowMs, int hold)
{
    const qint64 from = first || nowMs - due > AnimatedWebP::kResyncMs ? nowMs : due;
    return from + hold;
}

int pickLottieEntry(const QVector<ZipEntry> &entries)
{
    int best = -1;
    bool bestNamed = false;
    for (int i = 0; i < entries.size(); ++i) {
        const ZipEntry &e = entries.at(i);
        if (!e.name.endsWith(QLatin1String(".json"), Qt::CaseInsensitive))
            continue;
        const bool named = e.name.endsWith(QLatin1String("animation.json"), Qt::CaseInsensitive);
        if (best < 0 || (named && !bestNamed) || (named == bestNamed && e.size > entries.at(best).size)) {
            best = i;
            bestNamed = named;
        }
    }
    return best;
}

QByteArray lottieJson(const QByteArray &file, QString *error)
{
    QByteArray data = file;
    QString why;
    // .was - zip («PK»): описание сцены лежит в нём json-файлом.
    if (isZip(data)) {
        QVector<ZipEntry> entries;
        if (!zipEntries(data, &entries, &why)) {
            if (error)
                *error = QStringLiteral("архив .was не открылся — ") + why;
            return QByteArray();
        }
        const int pick = pickLottieEntry(entries);
        if (pick < 0) {
            if (error)
                *error = QStringLiteral("в архиве .was нет описания");
            return QByteArray();
        }
        QByteArray json;
        if (!zipRead(data, entries.at(pick), LottieFrames::kMaxJson, &json, &why)) {
            if (error)
                *error = QStringLiteral("архив .was не открылся — ") + why;
            return QByteArray();
        }
        data = json;
    }
    // Бывает и просто сжатым, как в MAX.
    if (isGzip(data)) {
        QByteArray json;
        if (!gunzip(data, LottieFrames::kMaxJson, &json, &why)) {
            if (error)
                *error = QStringLiteral("описание не распаковалось — ") + why;
            return QByteArray();
        }
        data = json;
    }
    if (data.isEmpty() && error)
        *error = QStringLiteral("пустое описание");
    return data;
}

// ----- WebP -----

AnimatedWebP::AnimatedWebP(const WebPApi *api, void *handle, int width, int height, int frames)
    : StickerFrames(width, height)
    , api_(api)
    , handle_(handle)
    , frames_(frames)
    , first_(true)
    , due_(0)
{
}

AnimatedWebP::~AnimatedWebP()
{
    if (handle_)
        api_->animClose(handle_);
}

AnimatedWebP *AnimatedWebP::open(const WebPApi *api, const QByteArray &data, int maxSide, qint64 nowMs)
{
    if (!api || data.size() < 12)
        return nullptr;
    const unsigned char *bytes = reinterpret_cast<const unsigned char *>(data.constData());
    if (api->isAnimated(bytes, data.size()) == 0)
        return nullptr;
    // Холст из заголовка - до открытия: разборщик libwebp сразу берёт под
    // него два буфера, а размер объявляет отправитель (media/webp.h).
    if (!webpSizeSane(api, data, kMaxAnimatedWebPPixels)) {
        note(QStringLiteral("стикер: холст движущегося WebP не годится"));
        return nullptr;
    }
    int width = 0;
    int height = 0;
    int frames = 0;
    int loops = 0;
    void *handle = api->animOpen(bytes, data.size(), maxSide, &width, &height, &frames, &loops);
    if (!handle)
        return nullptr;
    if (width <= 0 || height <= 0) {
        api->animClose(handle);
        return nullptr;
    }
    AnimatedWebP *made = nullptr;
    try {
        made = new AnimatedWebP(api, handle, width, height, frames);
    } catch (const std::bad_alloc &) {
        // Буфер кадра не нашёл памяти: разборщик - не забыть.
        api->animClose(handle);
        return nullptr;
    }
    // Первый кадр сразу: пока нет движения, есть картинка.
    if (made->advance(nowMs) != Changed) {
        delete made;
        return nullptr;
    }
    return made;
}

StickerFrames::Step AnimatedWebP::advance(qint64 nowMs)
{
    if (!handle_)
        return Failed;
    if (!first_ && nowMs < due_)
        return Same;
    unsigned char *buffer = reinterpret_cast<unsigned char *>(pixels_.data());
    int hold = api_->animNext(handle_, buffer);
    if (hold == 0) {
        // Кадры кончились - стикеры кружатся без конца.
        api_->animReset(handle_);
        hold = api_->animNext(handle_, buffer);
    }
    if (hold < 0)
        return Failed;
    due_ = nextWebPDue(due_, first_, nowMs, hold);
    first_ = false;
    return Changed;
}

// ----- Lottie -----

LottieFrames::LottieFrames(const LottieApi *api, void *handle, int side)
    : StickerFrames(side, side)
    , api_(api)
    , handle_(handle)
    , frames_(api->frames(handle))
    , frameMs_(lottieFrameMs(api->rate(handle)))
    , frame_(-1)
    , drawn_(false)
    , drawing_(false)
    , started_(false)
    , startedAt_(0)
{
}

LottieFrames::~LottieFrames()
{
    if (handle_)
        api_->close(handle_);
}

LottieFrames *LottieFrames::open(const LottieApi *api, const QByteArray &file, const QString &key, int side,
                                 qint64 nowMs)
{
    // Размер кадра задаёт приложение, а не файл: сцена любого объявленного
    // размера рисуется в side × side. Предел - на случай ошибки звавшего.
    if (!api || file.isEmpty() || side <= 0 || side > kMaxSide)
        return nullptr;
    QString error;
    const QByteArray json = lottieJson(file, &error);
    if (json.isEmpty()) {
        note(QStringLiteral("стикер: ") + error);
        return nullptr;
    }
    // Библиотека ждёт строку, оканчивающуюся нулём (constData() у QByteArray
    // она и есть).
    note(QStringLiteral("стикер: разбираем описание, %1 знаков").arg(json.size()));
    void *handle = api->open(json.constData(), key.toUtf8().constData());
    if (!handle) {
        note(QStringLiteral("стикер: описание не разобралось"));
        return nullptr;
    }
    LottieFrames *made = nullptr;
    try {
        made = new LottieFrames(api, handle, side);
    } catch (const std::bad_alloc &) {
        // Буфер кадра не нашёл памяти: сцену - не забыть.
        api->close(handle);
        return nullptr;
    }
    note(QStringLiteral("стикер: кадров %1, по %2 мс").arg(made->frames_).arg(made->frameMs_));

    // Пробный кадр: если сцена почему-то не рисуется, лучше выяснить это
    // сразу и оставить стикер картинкой.
    unsigned char probe[kProbeSide * kProbeSide * 4] = {};
    if (api->render(handle, 0, probe, kProbeSide, kProbeSide) == 0) {
        note(QStringLiteral("стикер: отрисовка сорвалась, код сбоя 0x") + hex8(api->fault()));
        delete made;
        return nullptr;
    }
    if (made->advance(nowMs) != Changed) {
        delete made;
        return nullptr;
    }
    return made;
}

StickerFrames::Step LottieFrames::advance(qint64 nowMs)
{
    if (!handle_ || frames_ <= 0)
        return Failed;
    // Повторный вход недопустим: отрисовщик к нему не готов.
    if (drawing_)
        return Same;
    if (!started_) {
        started_ = true;
        startedAt_ = nowMs;
    }
    const int frame = lottieFrameAt(nowMs - startedAt_, frameMs_, frames_);
    // Тот же кадр уже нарисован - буфер и так верный.
    if (drawn_ && frame == frame_)
        return Same;
    drawing_ = true;
    if (!drawn_)
        note(QStringLiteral("стикер: рисуем первый кадр"));
    const int ok = api_->render(handle_, frame, reinterpret_cast<unsigned char *>(pixels_.data()), width_, height_);
    drawing_ = false;
    if (ok == 0) {
        note(QStringLiteral("стикер: отрисовка сорвалась, код сбоя 0x") + hex8(api_->fault()));
        return Failed;
    }
    frame_ = frame;
    if (!drawn_) {
        drawn_ = true;
        note(QStringLiteral("стикер: первый кадр нарисован"));
    }
    return Changed;
}

}} // namespace wa::media
