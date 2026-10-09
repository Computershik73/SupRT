#pragma once

// Движущиеся стикеры - кадры по одному (Core/Media/AnimatedWebP.cs и
// Core/Media/LottieAnimation.cs C#-приложения, второе - из Lovit-WP).
//
// Здесь - источник кадров: открыть файл стикера, решить, когда пора
// следующий кадр, и нарисовать его в один и тот же буфер. Поверхность для
// XAML (WriteableBitmap) и общий таймер на все стикеры (33 мс, StickerPlayer)
// - в app/media/stickerplayer: WinRT в core/ нет. Так логика времени,
// распаковки и выбора описания проверяется тестами на столе.
//
// Буфер один на всё время: держать кадры разом негде (кадр 160×160 - это
// сто килобайт), и он не создаётся заново, а перерисовывается. Пиксели -
// BGRA с домноженной прозрачностью, как их ждёт WriteableBitmap.
//
// Два вида:
//   * движущийся WebP (большая часть анимированных стикеров WhatsApp):
//     кадры собирает LovitWebP (смешения, очистки - по файлу), у каждого
//     своя длительность; срок следующего считается от срока прежнего, а
//     после паузы больше 500 мс (стикер долго не будили) - от «сейчас», иначе
//     он бы нагонял пропущенное рывком;
//   * Lottie (.was WhatsApp - zip с animation/animation.json; сжатое gzip
//     описание - как .tgs и ответы CDN в Lovit): сцену рисует rlottie
//     (LovitLottie). Какой кадр показывать - по настоящему времени от
//     начала движения, а не «следующий за прежним»: отрисовка вектора на
//     телефоне не всегда поспевает за частотой стикера, и при счёте кадров
//     движение шло бы медленнее ровно во столько раз, во сколько мы не
//     успеваем; по времени неуспевание - это пропуск кадров, а темп верный.
//     Частота - из сцены, без нижнего предела (в Lovit предел в 25 мс
//     замедлял стикеры, снятые на 60 кадрах). Пробный кадр 8×8 при открытии:
//     если сцена не рисуется, лучше узнать сразу и оставить превью.
//     Описание - не больше 4 МБ (и в архиве, и распакованное): больше
//     стикеров не бывает.
//
// Размеры из файла не управляют памятью: холст движущегося WebP сверяется
// с пределом до открытия (media/webp.h), кадр Lottie - side × side, какой бы
// размер ни объявила сцена. Нехватка памяти на буфер кадра - «не вышло», а
// не исключение наружу.
//
// Время - аргументом (nowMs, монотонные миллисекунды одних и тех же часов),
// а не из системы: тест сам двигает часы. Повторный вход в отрисовку
// Lottie запрещён (в C# его ловили: ожидание в потоке окна прокачивало
// очередь, и таймер входил поверх незаконченной отрисовки) - флаг остался.
//
// Записи в журнал вокруг каждого шага Lottie - как в C#: падение внутри
// нативного кода уносит приложение мгновенно, и место узнаётся только по
// последней записи.
//
// Открытие можно звать с рабочего потока (app/ так и делает: разбор сцены
// бывает долгим), advance - потом с одного потока, по очереди.

#include <QtCore/QByteArray>
#include <QtCore/QString>
#include <QtCore/QVector>

#include "media/unzip.h"

namespace wa { namespace media {

struct LottieApi;
struct WebPApi;

class StickerFrames
{
public:
    enum Step {
        Same,       // кадр тот же (не пришло время) - перерисовывать нечего
        Changed,    // в pixels() - новый кадр
        Failed      // дальше не пойдёт; остаётся последний кадр
    };

    virtual ~StickerFrames() {}

    int width() const { return width_; }
    int height() const { return height_; }
    // width * height * 4, BGRA с домноженной прозрачностью.
    const QByteArray &pixels() const { return pixels_; }

    // Следующий кадр, если пришло его время.
    virtual Step advance(qint64 nowMs) = 0;

protected:
    StickerFrames(int width, int height);

    int width_;
    int height_;
    QByteArray pixels_;

private:
    StickerFrames(const StickerFrames &);
    StickerFrames &operator=(const StickerFrames &);
};

class AnimatedWebP : public StickerFrames
{
public:
    enum { kResyncMs = 500 };

    // nullptr - не движущийся WebP (или библиотеки нет, или она отказала).
    // Первый кадр уже в pixels(). maxSide - по большей стороне.
    static AnimatedWebP *open(const WebPApi *api, const QByteArray &data, int maxSide, qint64 nowMs);
    ~AnimatedWebP();

    Step advance(qint64 nowMs) override;
    int frames() const { return frames_; }

private:
    AnimatedWebP(const WebPApi *api, void *handle, int width, int height, int frames);

    const WebPApi *api_;
    void *handle_;
    int frames_;
    bool first_;
    qint64 due_;
};

class LottieFrames : public StickerFrames
{
public:
    enum {
        kMaxJson = 4 * 1024 * 1024,
        kMaxSide = 1024,            // кадр не крупнее (стикер в ленте - 160)
        kProbeSide = 8,
        kDefaultFrameMs = 40
    };

    // file - файл стикера как есть (.was, gzip или голый json); key - для
    // запаса сцен rlottie (id сообщения). nullptr - не вышло (причина - в
    // журнале), стикер остаётся превью. Первый кадр уже в pixels().
    static LottieFrames *open(const LottieApi *api, const QByteArray &file, const QString &key, int side,
                              qint64 nowMs);
    ~LottieFrames();

    Step advance(qint64 nowMs) override;
    int frames() const { return frames_; }
    int frameMs() const { return frameMs_; }

private:
    LottieFrames(const LottieApi *api, void *handle, int side);

    const LottieApi *api_;
    void *handle_;
    int frames_;
    int frameMs_;
    int frame_;
    bool drawn_;
    bool drawing_;
    bool started_;
    qint64 startedAt_;
};

// Описание сцены из файла стикера: zip (.was) - запись pickLottieEntry,
// gzip - распакованное, иначе - как есть. Пусто - не вышло (error - чем).
QByteArray lottieJson(const QByteArray &file, QString *error);
// Запись .was с описанием: *animation.json, иначе самая большая .json (при
// равенстве - первая по порядку). -1 - таких нет.
int pickLottieEntry(const QVector<ZipEntry> &entries);
// Сколько держится кадр Lottie: rate - кадров в секунду × 100.
int lottieFrameMs(int rate);
// Какой кадр показать через passedMs от начала движения.
int lottieFrameAt(qint64 passedMs, int frameMs, int frames);
// Срок следующего кадра WebP: hold мс от прежнего срока; в первый раз и
// после паузы больше kResyncMs - от nowMs.
qint64 nextWebPDue(qint64 due, bool first, qint64 nowMs, int hold);

}} // namespace wa::media
