// core/media/stickeranim и core/media/webp: источники кадров движущихся
// стикеров (Core/Media/AnimatedWebP.cs, Core/Media/LottieAnimation.cs C#) и
// неподвижный WebP (Core/Media/WebPImage.cs).
//
// Две половины:
//   * подделки таблиц LovitWebP / LovitLottie: время задаёт тест (nowMs), и
//     видно всё, что ушло в библиотеку, - сроки кадров WebP (длительности из
//     файла, сброс в конце, пересинхронизация после паузы > 500 мс), номер
//     кадра Lottie по времени (а не «следующий»), частота без нижнего
//     предела, пробный кадр 8×8, повторный вход, записи журнала как в C#;
//   * настоящие LovitWebP.dll / LovitLottie.dll (native/out/desktop-x64,
//     CMake кладёт их рядом с тестом, если они собраны; иначе - пропуск):
//     WebP 8×6 и движущийся 4×4 из PIL, сцена Lottie с красным квадратом -
//     голым json, .was (zip) и .tgs (gzip).
//
// И размеры, объявленные отправителем: крошечный файл, заявивший
// 16383×16383 (неподвижный) или холст 5000×5000 (движущийся), не доходит до
// разбора вовсе - ни у подделки, ни у настоящей библиотеки.

#include <QtTest/QtTest>

#include <QtZlib/zlib.h>

#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "log/log.h"
#include "media/lovit.h"
#include "media/stickeranim.h"
#include "media/webp.h"

using namespace wa::media;

namespace {

// ----- подделка LovitWebP -----

struct FakeWebP {
    bool animated;
    int width;              // заявлено в заголовке
    int height;
    int openedWidth;        // что отдал animOpen; -1 - то же, что заявлено
    bool openFails;
    std::vector<int> holds;     // длительность кадра i; -1 - отказ
    int next;                   // номер следующего кадра
    int resets;
    int opened;
    int closed;
    int decoded;
    int maxSide;
    std::vector<int> shown;     // какие кадры отдавались

    void reset(const std::vector<int> &h)
    {
        animated = true;
        width = 4;
        height = 3;
        openedWidth = -1;
        openFails = false;
        holds = h;
        next = 0;
        resets = 0;
        opened = 0;
        closed = 0;
        decoded = 0;
        maxSide = -1;
        shown.clear();
    }
};

FakeWebP g_webp;
int g_handle = 0;

int __cdecl webpIsWebP(const unsigned char *, int) { return 1; }
int __cdecl webpSize(const unsigned char *, int, int *w, int *h) { *w = g_webp.width; *h = g_webp.height; return 1; }
unsigned char *__cdecl webpDecode(const unsigned char *, int, int, int *, int *) { ++g_webp.decoded; return nullptr; }
void __cdecl webpFree(unsigned char *) {}
int __cdecl webpIsAnimated(const unsigned char *, int) { return g_webp.animated ? 1 : 0; }

void *__cdecl webpOpen(const unsigned char *, int, int maxSide, int *w, int *h, int *frames, int *loops)
{
    ++g_webp.opened;
    g_webp.maxSide = maxSide;
    *w = g_webp.openedWidth >= 0 ? g_webp.openedWidth : g_webp.width;
    *h = g_webp.height;
    *frames = int(g_webp.holds.size());
    *loops = 0;
    return g_webp.openFails ? nullptr : &g_handle;
}

int __cdecl webpNext(void *, unsigned char *buffer)
{
    if (g_webp.next >= int(g_webp.holds.size()))
        return 0;
    const int frame = g_webp.next++;
    const int hold = g_webp.holds[size_t(frame)];
    if (hold < 0)
        return -1;
    memset(buffer, frame + 1, size_t(g_webp.width * g_webp.height * 4));
    g_webp.shown.push_back(frame);
    return hold;
}

void __cdecl webpReset(void *) { ++g_webp.resets; g_webp.next = 0; }
void __cdecl webpClose(void *) { ++g_webp.closed; }

const WebPApi kFakeWebP = {
    webpIsWebP, webpSize, webpDecode, webpFree, webpIsAnimated, webpOpen, webpNext, webpReset, webpClose
};

// ----- подделка LovitLottie -----

struct FakeLottie {
    int frames;
    int rate;
    bool probeFails;
    int failFrame;              // >= 0 - этот кадр не рисуется
    std::string json;           // что пришло в open (до нуля)
    size_t jsonLength;          // strlen - строка с нулём на конце
    std::string key;
    std::vector<int> rendered;  // кадры (без пробного)
    std::vector<int> sides;
    int closed;
    StickerFrames *reenter;     // зайти в advance изнутри отрисовки
    StickerFrames::Step reentered;

    void reset()
    {
        frames = 30;
        rate = 3000;
        probeFails = false;
        failFrame = -1;
        json.clear();
        jsonLength = 0;
        key.clear();
        rendered.clear();
        sides.clear();
        closed = 0;
        reenter = nullptr;
        reentered = StickerFrames::Failed;
    }
};

FakeLottie g_lottie;
int g_scene = 0;

void *__cdecl lottieOpen(const char *json, const char *key)
{
    g_lottie.json = json;
    g_lottie.jsonLength = strlen(json);
    g_lottie.key = key;
    return std::string(json) == "bad" ? nullptr : &g_scene;
}

int __cdecl lottieFrames(void *) { return g_lottie.frames; }
int __cdecl lottieRate(void *) { return g_lottie.rate; }

int __cdecl lottieRender(void *, int frame, unsigned char *buffer, int width, int height)
{
    g_lottie.sides.push_back(width);
    if (width == LottieFrames::kProbeSide && height == LottieFrames::kProbeSide)
        return g_lottie.probeFails ? 0 : 1;
    if (g_lottie.reenter) {
        StickerFrames *again = g_lottie.reenter;
        g_lottie.reenter = nullptr;
        g_lottie.reentered = again->advance(1000000);
    }
    if (frame == g_lottie.failFrame)
        return 0;
    g_lottie.rendered.push_back(frame);
    memset(buffer, (frame % 250) + 1, size_t(width * height * 4));
    return 1;
}

unsigned long __cdecl lottieFault() { return 0xC0000005UL; }
void __cdecl lottieClose(void *) { ++g_lottie.closed; }

const LottieApi kFakeLottie = { lottieOpen, lottieFrames, lottieRate, lottieRender, lottieFault, lottieClose };

// ----- настоящие файлы (fixtures.py: PIL, json, zipfile, gzip) -----

// 8×6 без потерь: левая половина красная, правая синяя.
const char kStaticWebP[] = "UklGRiQAAABXRUJQVlA4TBcAAAAvB0ABAA8Q87//8x8OAIJI8N9rIqL/IQA=";
// 4×4, три кадра: красный 100 мс, зелёный 200 мс, синий 300 мс.
const char kAnimWebP[] =
    "UklGRrQAAABXRUJQVlA4WAoAAAACAAAAAwAAAwAAQU5JTQYAAAAAAAAAAABBTk1GKAAAAAAAAAAAAAMAAAMAAGQAAAJWUDhMDwAAAC8D"
    "wAAABxD9j/4HIqL/AQBBTk1GKAAAAAAAAAAAAAMAAAMAAMgAAABWUDhMDwAAAC8DwAAAB9D/iP4HIqL/AQBBTk1GKAAAAAAAAAAAAAMA"
    "AAMAACwBAABWUDhMDwAAAC8DwAAABxDR//4HIqL/AQA=";
// Сцена 64×64, 30 кадров/с, 30 кадров: красный квадрат 40×40 посередине.
const char kSceneJson[] =
    "{\"v\":\"5.5.2\",\"fr\":30,\"ip\":0,\"op\":30,\"w\":64,\"h\":64,\"nm\":\"t\",\"ddd\":0,\"assets\":[],"
    "\"layers\":[{\"ddd\":0,\"ind\":1,\"ty\":4,\"nm\":\"sq\",\"sr\":1,\"ip\":0,\"op\":30,\"st\":0,\"bm\":0,"
    "\"ks\":{\"o\":{\"a\":0,\"k\":100},\"r\":{\"a\":0,\"k\":0},\"p\":{\"a\":0,\"k\":[32,32,0]},"
    "\"a\":{\"a\":0,\"k\":[0,0,0]},\"s\":{\"a\":0,\"k\":[100,100,100]}},"
    "\"shapes\":[{\"ty\":\"gr\",\"nm\":\"g\",\"it\":["
    "{\"ty\":\"rc\",\"nm\":\"r\",\"d\":1,\"p\":{\"a\":0,\"k\":[0,0]},\"s\":{\"a\":0,\"k\":[40,40]},\"r\":{\"a\":0,\"k\":0}},"
    "{\"ty\":\"fl\",\"nm\":\"f\",\"c\":{\"a\":0,\"k\":[1,0,0,1]},\"o\":{\"a\":0,\"k\":100},\"r\":1},"
    "{\"ty\":\"tr\",\"p\":{\"a\":0,\"k\":[0,0]},\"a\":{\"a\":0,\"k\":[0,0]},\"s\":{\"a\":0,\"k\":[100,100]},"
    "\"r\":{\"a\":0,\"k\":0},\"o\":{\"a\":0,\"k\":100}}]}]}]}";

// Та же сцена в .was от zipfile Python (animation/animation.json среди
// других json).
const char kSceneWas[] =
    "UEsDBBQAAAAIAMmRSV3v3wi7DwAAAA0AAAAiAAAAYW5pbWF0aW9uL2FuaW1hdGlvbl9zZWNvbmRhcnkuanNvbqtWKlOyUjLVM9UzUqoF"
    "AFBLAwQUAAAACADJkUldgeAJSeEAAABhAgAAGAAAAGFuaW1hdGlvbi9hbmltYXRpb24uanNvbnWQy46DMAxF/+WurcoBOgv/SsWCKdCi"
    "vpgkalWh/PvICXQGShXldW5iX3vAHYLtZrvJQGgtJGdC10OYcOvT9QH5KgjHtF0vEHgQ6rqOzyrnGu8gu5Jwrp6N1fPwkrtrDTEE/4RM"
    "390PCM5GvkjmfLx+X+J2cpABN12qBCCGORDsjCnpZ2SXZ5RnxGUghf8VJk7czblhpnGWQeVj1TepGDWPg8Xo/wBC5/8Uu58UfZLqXdhZ"
    "T1kwFZEvywk0hm7PU+gWhP3CsVZCRgN86JF5BfJqbd3Ue38+d2fN7Fr2UMbxC1BLAwQUAAAACADJkUldNRTy1wYAAAAEAAAAFgAAAGFu"
    "aW1hdGlvbi9tZXRhZGF0YS50eHTLTS1JBABQSwECFAAUAAAACADJkUld798Iuw8AAAANAAAAIgAAAAAAAAAAAAAAgAEAAAAAYW5pbWF0"
    "aW9uL2FuaW1hdGlvbl9zZWNvbmRhcnkuanNvblBLAQIUABQAAAAIAMmRSV2B4AlJ4QAAAGECAAAYAAAAAAAAAAAAAACAAU8AAABhbmlt"
    "YXRpb24vYW5pbWF0aW9uLmpzb25QSwECFAAUAAAACADJkUldNRTy1wYAAAAEAAAAFgAAAAAAAAAAAAAAgAFmAQAAYW5pbWF0aW9uL21l"
    "dGFkYXRhLnR4dFBLBQYAAAAAAwADANoAAACgAQAAAAA=";

QByteArray gzipOf(const QByteArray &data)
{
    z_stream s;
    memset(&s, 0, sizeof(s));
    deflateInit2(&s, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 16 + MAX_WBITS, 8, Z_DEFAULT_STRATEGY);
    QByteArray out(int(deflateBound(&s, uLong(data.size()))) + 64, '\0');
    s.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(data.constData()));
    s.avail_in = uInt(data.size());
    s.next_out = reinterpret_cast<Bytef *>(out.data());
    s.avail_out = uInt(out.size());
    deflate(&s, Z_FINISH);
    out.resize(int(s.total_out));
    deflateEnd(&s);
    return out;
}

// Точка BGRA картинки width точек в ширину.
QByteArray pixelAt(const QByteArray &bgra, int width, int x, int y)
{
    return bgra.mid((y * width + x) * 4, 4);
}

QByteArray bgra(int b, int g, int r, int a)
{
    QByteArray p(4, '\0');
    p[0] = char(b);
    p[1] = char(g);
    p[2] = char(r);
    p[3] = char(a);
    return p;
}

bool allBytes(const QByteArray &data, char value)
{
    for (int i = 0; i < data.size(); ++i) {
        if (data.at(i) != value)
            return false;
    }
    return !data.isEmpty();
}

} // namespace

class TestStickerAnim : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();

    void timingHelpers();
    void webpHeader();
    void webpNotAnimated();
    void webpOpenFails();
    void webpFirstFrameAndDurations();
    void webpResyncAfterPause();
    void webpCatchUpWithinWindow();
    void webpFailure();
    void lottieOpensEveryFileKind();
    void lottieBadScene();
    void lottieProbeFails();
    void lottieFrameRate();
    void lottieFrameByTime();
    void lottieRenderFails();
    void lottieNoReentry();

    void webpHugeRefused();
    void lottieSideLimit();

    void realWebP();
    void realAnimatedWebP();
    void realLottie();
    void realHugeWebPRefused();

private:
    QTemporaryDir dir_;
};

void TestStickerAnim::initTestCase()
{
    wa::Log::open(dir_.path(), QStringLiteral("0.0.0.1"));
    wa::Log::setDetailed(true);
}

void TestStickerAnim::init()
{
    g_webp.reset(std::vector<int>());
    g_lottie.reset();
}

void TestStickerAnim::timingHelpers()
{
    // Частота × 100 -> мс кадра: 30 к/с - 33, 60 - 16, 29,97 - 33; без
    // частоты - 40; нижнего предела нет, кроме «не ноль».
    QCOMPARE(lottieFrameMs(3000), 33);
    QCOMPARE(lottieFrameMs(6000), 16);
    QCOMPARE(lottieFrameMs(2997), 33);
    QCOMPARE(lottieFrameMs(2500), 40);
    QCOMPARE(lottieFrameMs(0), 40);
    QCOMPARE(lottieFrameMs(-5), 40);
    QCOMPARE(lottieFrameMs(200000), 1);
    QCOMPARE(lottieFrameMs(12000), 8);

    QCOMPARE(lottieFrameAt(0, 33, 30), 0);
    QCOMPARE(lottieFrameAt(32, 33, 30), 0);
    QCOMPARE(lottieFrameAt(33, 33, 30), 1);
    QCOMPARE(lottieFrameAt(33 * 29 + 32, 33, 30), 29);
    QCOMPARE(lottieFrameAt(33 * 30, 33, 30), 0);
    QCOMPARE(lottieFrameAt(33 * 31, 33, 30), 1);
    QCOMPARE(lottieFrameAt(qint64(33) * 30 * 1000000 + 66, 33, 30), 2);   // сутки работы - без переполнения
    QCOMPARE(lottieFrameAt(-10, 33, 30), 0);

    // Срок кадра WebP.
    QCOMPARE(nextWebPDue(0, true, 1000, 100), qint64(1100));        // первый - от сейчас
    QCOMPARE(nextWebPDue(1100, false, 1100, 200), qint64(1300));    // вовремя
    QCOMPARE(nextWebPDue(1100, false, 1150, 200), qint64(1300));    // опоздали - от прежнего срока
    QCOMPARE(nextWebPDue(1100, false, 1600, 200), qint64(1300));    // ровно 500 - ещё нагоняем
    QCOMPARE(nextWebPDue(1100, false, 1601, 200), qint64(1801));    // больше 500 - от сейчас
}

void TestStickerAnim::webpHeader()
{
    QVERIFY(isWebP(QByteArray::fromBase64(kStaticWebP)));
    QVERIFY(isWebP(QByteArray::fromBase64(kAnimWebP)));
    QVERIFY(!isWebP(QByteArray("RIFF\x10\0\0\0WAVEfmt ", 16)));
    QVERIFY(!isWebP(QByteArray("RIFF")));
    QVERIFY(!isWebP(QByteArray("\x89PNG\r\n\x1a\n0000")));
    // Без библиотеки (или не WebP) - пусто.
    QVERIFY(decodeWebP(nullptr, QByteArray::fromBase64(kStaticWebP), 0).isNull());
    QVERIFY(decodeWebP(&kFakeWebP, QByteArray("not a webp at all"), 0).isNull());
}

void TestStickerAnim::webpNotAnimated()
{
    g_webp.reset(std::vector<int>(1, 100));
    g_webp.animated = false;
    std::unique_ptr<AnimatedWebP> a(AnimatedWebP::open(&kFakeWebP, QByteArray(64, 'x'), 160, 1000));
    QVERIFY(!a);
    QCOMPARE(g_webp.opened, 0);
    QVERIFY(!AnimatedWebP::open(nullptr, QByteArray(64, 'x'), 160, 1000));
    QVERIFY(!AnimatedWebP::open(&kFakeWebP, QByteArray(4, 'x'), 160, 1000));
}

void TestStickerAnim::webpOpenFails()
{
    g_webp.reset(std::vector<int>(3, 100));
    g_webp.openFails = true;
    QVERIFY(!AnimatedWebP::open(&kFakeWebP, QByteArray(64, 'x'), 160, 1000));
    // Пустой холст после открытия - не стикер: открытое закрывается.
    g_webp.reset(std::vector<int>(3, 100));
    g_webp.openedWidth = 0;
    QVERIFY(!AnimatedWebP::open(&kFakeWebP, QByteArray(64, 'x'), 160, 1000));
    QCOMPARE(g_webp.opened, 1);
    QCOMPARE(g_webp.closed, 1);
    // Пустой холст уже в заголовке - и не открывается.
    g_webp.reset(std::vector<int>(3, 100));
    g_webp.width = 0;
    QVERIFY(!AnimatedWebP::open(&kFakeWebP, QByteArray(64, 'x'), 160, 1000));
    QCOMPARE(g_webp.opened, 0);
    // Первый кадр не дался - тоже.
    std::vector<int> bad;
    bad.push_back(-1);
    bad.push_back(100);
    g_webp.reset(bad);
    QVERIFY(!AnimatedWebP::open(&kFakeWebP, QByteArray(64, 'x'), 160, 1000));
    QCOMPARE(g_webp.closed, 1);
}

void TestStickerAnim::webpFirstFrameAndDurations()
{
    std::vector<int> holds;
    holds.push_back(100);
    holds.push_back(200);
    holds.push_back(300);
    g_webp.reset(holds);
    std::unique_ptr<AnimatedWebP> a(AnimatedWebP::open(&kFakeWebP, QByteArray(64, 'x'), 160, 1000));
    QVERIFY(a);
    QCOMPARE(g_webp.maxSide, 160);
    QCOMPARE(a->width(), 4);
    QCOMPARE(a->height(), 3);
    QCOMPARE(a->frames(), 3);
    QCOMPARE(a->pixels().size(), 4 * 3 * 4);
    QVERIFY(allBytes(a->pixels(), 1));          // первый кадр - сразу

    QCOMPARE(a->advance(1050), StickerFrames::Same);
    QCOMPARE(a->advance(1099), StickerFrames::Same);
    QCOMPARE(a->advance(1100), StickerFrames::Changed);
    QVERIFY(allBytes(a->pixels(), 2));
    QCOMPARE(a->advance(1299), StickerFrames::Same);
    QCOMPARE(a->advance(1300), StickerFrames::Changed);
    QVERIFY(allBytes(a->pixels(), 3));
    // Кадры кончились - с начала, без конца.
    QCOMPARE(a->advance(1600), StickerFrames::Changed);
    QCOMPARE(g_webp.resets, 1);
    QVERIFY(allBytes(a->pixels(), 1));
    QCOMPARE(a->advance(1699), StickerFrames::Same);
    QCOMPARE(a->advance(1700), StickerFrames::Changed);
    QVERIFY(allBytes(a->pixels(), 2));
    a.reset();
    QCOMPARE(g_webp.closed, 1);
}

void TestStickerAnim::webpResyncAfterPause()
{
    std::vector<int> holds(5, 100);
    g_webp.reset(holds);
    std::unique_ptr<AnimatedWebP> a(AnimatedWebP::open(&kFakeWebP, QByteArray(64, 'x'), 160, 0));
    QVERIFY(a);
    // Срок был 100; разбудили через две секунды - не нагоняем пропущенное
    // рывком, а идём от «сейчас».
    QCOMPARE(a->advance(2000), StickerFrames::Changed);
    QCOMPARE(a->advance(2099), StickerFrames::Same);
    QCOMPARE(a->advance(2100), StickerFrames::Changed);
    QCOMPARE(g_webp.shown.size(), size_t(3));
}

void TestStickerAnim::webpCatchUpWithinWindow()
{
    std::vector<int> holds(5, 100);
    g_webp.reset(holds);
    std::unique_ptr<AnimatedWebP> a(AnimatedWebP::open(&kFakeWebP, QByteArray(64, 'x'), 160, 0));
    QVERIFY(a);
    // Опоздали на 400 мс (меньше 500): срок считается от прежнего, и
    // следующие кадры идут сразу - темп файла сохраняется.
    QCOMPARE(a->advance(500), StickerFrames::Changed);     // срок был 100 -> следующий 200
    QCOMPARE(a->advance(500), StickerFrames::Changed);     // 200 -> 300
    QCOMPARE(a->advance(500), StickerFrames::Changed);     // 300 -> 400
    QCOMPARE(a->advance(500), StickerFrames::Changed);     // 400 -> 500
    QCOMPARE(a->advance(500), StickerFrames::Changed);     // 500 -> 600 (с начала)
    QCOMPARE(a->advance(500), StickerFrames::Same);
}

void TestStickerAnim::webpFailure()
{
    std::vector<int> holds;
    holds.push_back(100);
    holds.push_back(-1);
    g_webp.reset(holds);
    std::unique_ptr<AnimatedWebP> a(AnimatedWebP::open(&kFakeWebP, QByteArray(64, 'x'), 160, 0));
    QVERIFY(a);
    QCOMPARE(a->advance(100), StickerFrames::Failed);
    QVERIFY(allBytes(a->pixels(), 1));              // остаётся последний кадр
}

void TestStickerAnim::lottieOpensEveryFileKind()
{
    const QByteArray scene(kSceneJson);
    QList<QByteArray> files;
    files << scene << gzipOf(scene) << QByteArray::fromBase64(kSceneWas);
    for (int i = 0; i < files.size(); ++i) {
        g_lottie.reset();
        std::unique_ptr<LottieFrames> l(LottieFrames::open(&kFakeLottie, files.at(i),
                                                           QStringLiteral("3EB0A1"), 160, 5000));
        QVERIFY(l);
        // Сцена дошла целиком и с нулём на конце; ключ - id сообщения.
        QCOMPARE(QByteArray(g_lottie.json.c_str()), scene);
        QCOMPARE(g_lottie.jsonLength, size_t(scene.size()));
        QCOMPARE(QByteArray(g_lottie.key.c_str()), QByteArray("3EB0A1"));
        QCOMPARE(l->frames(), 30);
        QCOMPARE(l->frameMs(), 33);
        QCOMPARE(l->width(), 160);
        QCOMPARE(l->height(), 160);
        // Пробный кадр 8×8, потом первый настоящий - нулевой, 160×160.
        QCOMPARE(g_lottie.sides.size(), size_t(2));
        QCOMPARE(g_lottie.sides[0], 8);
        QCOMPARE(g_lottie.sides[1], 160);
        QCOMPARE(g_lottie.rendered.size(), size_t(1));
        QCOMPARE(g_lottie.rendered[0], 0);
        QVERIFY(allBytes(l->pixels(), 1));
    }
    const QString log = wa::Log::recent();
    QVERIFY(log.contains(QStringLiteral("[chat] стикер: разбираем описание, %1 знаков").arg(scene.size())));
    QVERIFY(log.contains(QStringLiteral("[chat] стикер: кадров 30, по 33 мс")));
    QVERIFY(log.contains(QStringLiteral("[chat] стикер: рисуем первый кадр")));
    QVERIFY(log.contains(QStringLiteral("[chat] стикер: первый кадр нарисован")));
}

void TestStickerAnim::lottieBadScene()
{
    QVERIFY(!LottieFrames::open(&kFakeLottie, QByteArray("bad"), QString(), 160, 0));
    QVERIFY(wa::Log::recent().contains(QStringLiteral("[chat] стикер: описание не разобралось")));
    QVERIFY(!LottieFrames::open(&kFakeLottie, QByteArray(), QString(), 160, 0));
    QVERIFY(!LottieFrames::open(nullptr, QByteArray(kSceneJson), QString(), 160, 0));
    // Испорченный архив - причина в журнале, до библиотеки не доходит.
    g_lottie.reset();
    QVERIFY(!LottieFrames::open(&kFakeLottie, QByteArray("PK this is not a zip"), QString(), 160, 0));
    QVERIFY(g_lottie.json.empty());
    QVERIFY(wa::Log::recent().contains(QStringLiteral("[chat] стикер: архив .was не открылся — ")));
}

void TestStickerAnim::lottieProbeFails()
{
    g_lottie.probeFails = true;
    QVERIFY(!LottieFrames::open(&kFakeLottie, QByteArray(kSceneJson), QString(), 160, 0));
    QCOMPARE(g_lottie.closed, 1);
    QVERIFY(g_lottie.rendered.empty());
    QVERIFY(wa::Log::recent().contains(QStringLiteral("[chat] стикер: отрисовка сорвалась, код сбоя 0xC0000005")));
}

void TestStickerAnim::lottieFrameRate()
{
    g_lottie.rate = 6000;
    std::unique_ptr<LottieFrames> l(LottieFrames::open(&kFakeLottie, QByteArray(kSceneJson), QString(), 64, 0));
    QVERIFY(l);
    QCOMPARE(l->frameMs(), 16);         // 60 к/с - не замедляем до 25 мс, как было в Lovit
    g_lottie.reset();
    g_lottie.rate = 0;
    l.reset(LottieFrames::open(&kFakeLottie, QByteArray(kSceneJson), QString(), 64, 0));
    QCOMPARE(l->frameMs(), 40);
}

void TestStickerAnim::lottieFrameByTime()
{
    std::unique_ptr<LottieFrames> l(LottieFrames::open(&kFakeLottie, QByteArray(kSceneJson), QString(), 64, 5000));
    QVERIFY(l);
    g_lottie.rendered.clear();
    // Тот же кадр - не перерисовывается.
    QCOMPARE(l->advance(5010), StickerFrames::Same);
    QVERIFY(g_lottie.rendered.empty());
    QCOMPARE(l->advance(5033), StickerFrames::Changed);
    // Отрисовка не поспевает (будят редко) - кадры пропускаются, темп верный.
    QCOMPARE(l->advance(5000 + 33 * 10), StickerFrames::Changed);
    QCOMPARE(l->advance(5000 + 33 * 29), StickerFrames::Changed);
    QCOMPARE(l->advance(5000 + 33 * 30), StickerFrames::Changed);     // по кругу
    QCOMPARE(l->advance(5000 + 33 * 30 + 5), StickerFrames::Same);
    QCOMPARE(l->advance(5000 + 33 * 45), StickerFrames::Changed);
    std::vector<int> expected;
    expected.push_back(1);
    expected.push_back(10);
    expected.push_back(29);
    expected.push_back(0);
    expected.push_back(15);
    QCOMPARE(g_lottie.rendered, expected);
    QVERIFY(allBytes(l->pixels(), 16));
}

void TestStickerAnim::lottieRenderFails()
{
    g_lottie.failFrame = 2;
    std::unique_ptr<LottieFrames> l(LottieFrames::open(&kFakeLottie, QByteArray(kSceneJson), QString(), 64, 0));
    QVERIFY(l);
    QCOMPARE(l->advance(33), StickerFrames::Changed);
    QCOMPARE(l->advance(66), StickerFrames::Failed);
    QVERIFY(allBytes(l->pixels(), 2));               // остаётся последний кадр
    // Не нарисовался даже первый - не стикер.
    g_lottie.reset();
    g_lottie.failFrame = 0;
    QVERIFY(!LottieFrames::open(&kFakeLottie, QByteArray(kSceneJson), QString(), 64, 0));
    QCOMPARE(g_lottie.closed, 1);
}

void TestStickerAnim::lottieNoReentry()
{
    std::unique_ptr<LottieFrames> l(LottieFrames::open(&kFakeLottie, QByteArray(kSceneJson), QString(), 64, 0));
    QVERIFY(l);
    // Таймер вошёл поверх незаконченной отрисовки - тот же кадр, без входа в
    // библиотеку.
    g_lottie.reenter = l.get();
    g_lottie.rendered.clear();
    QCOMPARE(l->advance(33), StickerFrames::Changed);
    QCOMPARE(g_lottie.reentered, StickerFrames::Same);
    QCOMPARE(g_lottie.rendered.size(), size_t(1));
}

void TestStickerAnim::realWebP()
{
    const WebPApi *api = webpApi();
    if (!api)
        QSKIP("LovitWebP.dll is not next to the test (native\\out\\desktop-x64 not built)");
    const QByteArray file = QByteArray::fromBase64(kStaticWebP);
    QCOMPARE(api->isWebP(reinterpret_cast<const unsigned char *>(file.constData()), file.size()), 1);
    const Pixels full = decodeWebP(api, file, 0);
    QCOMPARE(full.width, 8);
    QCOMPARE(full.height, 6);
    QCOMPARE(full.bgra.size(), 8 * 6 * 4);
    QCOMPARE(pixelAt(full.bgra, 8, 0, 0), bgra(0, 0, 255, 255));        // красный
    QCOMPARE(pixelAt(full.bgra, 8, 7, 5), bgra(255, 0, 0, 255));        // синий
    // Уменьшение - по большей стороне, самой библиотекой.
    const Pixels half = decodeWebP(api, file, 4);
    QCOMPARE(half.width, 4);
    QCOMPARE(half.height, 3);
    // Неподвижный - не движущийся.
    QVERIFY(!AnimatedWebP::open(api, file, 160, 0));
}

void TestStickerAnim::realAnimatedWebP()
{
    const WebPApi *api = webpApi();
    if (!api)
        QSKIP("LovitWebP.dll is not next to the test (native\\out\\desktop-x64 not built)");
    const QByteArray file = QByteArray::fromBase64(kAnimWebP);
    std::unique_ptr<AnimatedWebP> a(AnimatedWebP::open(api, file, 160, 1000));
    QVERIFY(a);
    QCOMPARE(a->width(), 4);
    QCOMPARE(a->height(), 4);
    QCOMPARE(a->frames(), 3);
    QCOMPARE(pixelAt(a->pixels(), 4, 1, 1), bgra(0, 0, 255, 255));      // красный 100 мс
    QCOMPARE(a->advance(1099), StickerFrames::Same);
    QCOMPARE(a->advance(1100), StickerFrames::Changed);
    QCOMPARE(pixelAt(a->pixels(), 4, 1, 1), bgra(0, 255, 0, 255));      // зелёный 200 мс
    QCOMPARE(a->advance(1299), StickerFrames::Same);
    QCOMPARE(a->advance(1300), StickerFrames::Changed);
    QCOMPARE(pixelAt(a->pixels(), 4, 1, 1), bgra(255, 0, 0, 255));      // синий 300 мс
    QCOMPARE(a->advance(1600), StickerFrames::Changed);
    QCOMPARE(pixelAt(a->pixels(), 4, 1, 1), bgra(0, 0, 255, 255));      // снова красный
    // Движение выключено - неподвижная картинка из первого кадра (сам
    // libwebp движущийся неподвижным разбором не открывает).
    const Pixels first = decodeWebP(api, file, 0);
    QCOMPARE(first.width, 4);
    QCOMPARE(first.height, 4);
    QCOMPARE(pixelAt(first.bgra, 4, 2, 2), bgra(0, 0, 255, 255));
}

void TestStickerAnim::realLottie()
{
    const LottieApi *api = lottieApi();
    if (!api)
        QSKIP("LovitLottie.dll is not next to the test (native\\out\\desktop-x64 not built)");
    const QByteArray scene(kSceneJson);
    QList<QByteArray> files;
    files << scene << gzipOf(scene) << QByteArray::fromBase64(kSceneWas);
    for (int i = 0; i < files.size(); ++i) {
        std::unique_ptr<LottieFrames> l(LottieFrames::open(api, files.at(i), QStringLiteral("real%1").arg(i), 32, 0));
        QVERIFY(l);
        // rlottie считает кадры с обоих концов: ip 0 ... op 30 - это 31.
        QCOMPARE(l->frames(), 31);
        QCOMPARE(l->frameMs(), 33);
        // 64 -> 32: квадрат 20×20 посередине, красный; угол - прозрачный.
        QCOMPARE(pixelAt(l->pixels(), 32, 16, 16), bgra(0, 0, 255, 255));
        QCOMPARE(pixelAt(l->pixels(), 32, 1, 1), bgra(0, 0, 0, 0));
        QCOMPARE(l->advance(40), StickerFrames::Changed);
        QCOMPARE(l->advance(50), StickerFrames::Same);
    }
}

namespace {

void putLe(QByteArray *out, quint32 value, int bytes)
{
    for (int i = 0; i < bytes; ++i)
        out->append(char((value >> (8 * i)) & 0xFF));
}

// RIFF....WEBP вокруг одного куска.
QByteArray riff(const char *tag, const QByteArray &chunk)
{
    QByteArray body("WEBP");
    body.append(tag, 4);
    putLe(&body, quint32(chunk.size()), 4);
    body.append(chunk);
    if (chunk.size() % 2)
        body.append(char(0));
    QByteArray file("RIFF");
    putLe(&file, quint32(body.size()), 4);
    file.append(body);
    return file;
}

// Без сжатия (VP8L): заявлено width × height, данных - на пару байт.
QByteArray losslessHeader(int width, int height)
{
    QByteArray chunk;
    chunk.append(char(0x2f));
    putLe(&chunk, quint32(width - 1) | (quint32(height - 1) << 14), 4);
    chunk.append(QByteArray(8, char(0)));
    return riff("VP8L", chunk);
}

// Движущийся (VP8X с отметкой анимации): холст width × height.
QByteArray animatedHeader(int width, int height)
{
    QByteArray chunk;
    chunk.append(char(0x02));
    chunk.append(QByteArray(3, char(0)));
    putLe(&chunk, quint32(width - 1), 3);
    putLe(&chunk, quint32(height - 1), 3);
    return riff("VP8X", chunk);
}

} // namespace

void TestStickerAnim::webpHugeRefused()
{
    const QByteArray file = losslessHeader(16383, 16383);
    // Заявлено слишком много - в библиотеку не идём вовсе.
    g_webp.reset(std::vector<int>(3, 100));
    g_webp.animated = false;
    g_webp.width = 16383;
    g_webp.height = 16383;
    QVERIFY(!webpSizeSane(&kFakeWebP, file, kMaxWebPPixels));
    QVERIFY(decodeWebP(&kFakeWebP, file, 0).isNull());
    QVERIFY(decodeWebP(&kFakeWebP, file, 160).isNull());
    QCOMPARE(g_webp.decoded, 0);
    // Движущийся с огромным холстом - не открывается.
    g_webp.animated = true;
    g_webp.width = 5000;
    g_webp.height = 5000;
    QVERIFY(!AnimatedWebP::open(&kFakeWebP, QByteArray(64, 'x'), 160, 1000));
    QVERIFY(decodeWebP(&kFakeWebP, file, 160).isNull());
    QCOMPARE(g_webp.opened, 0);
    QVERIFY(wa::Log::recent().contains(QStringLiteral("[chat] стикер: холст движущегося WebP не годится")));
    // На самой границе - можно; пустой размер - нельзя.
    g_webp.width = 2048;
    g_webp.height = 2048;
    QVERIFY(webpSizeSane(&kFakeWebP, file, kMaxAnimatedWebPPixels));
    QVERIFY(!webpSizeSane(&kFakeWebP, file, kMaxAnimatedWebPPixels - 1));
    g_webp.width = 0;
    QVERIFY(!webpSizeSane(&kFakeWebP, file, kMaxWebPPixels));
    QVERIFY(!webpSizeSane(nullptr, file, kMaxWebPPixels));
    QVERIFY(!webpSizeSane(&kFakeWebP, QByteArray(), kMaxWebPPixels));
    // Обычный стикер по-прежнему открывается.
    g_webp.reset(std::vector<int>(3, 100));
    std::unique_ptr<AnimatedWebP> ok(AnimatedWebP::open(&kFakeWebP, QByteArray(64, 'x'), 160, 1000));
    QVERIFY(ok);
}

void TestStickerAnim::lottieSideLimit()
{
    const QByteArray scene(kSceneJson);
    QVERIFY(!LottieFrames::open(&kFakeLottie, scene, QStringLiteral("big"), LottieFrames::kMaxSide + 1, 0));
    QVERIFY(g_lottie.json.empty());                     // до библиотеки не дошло
    std::unique_ptr<LottieFrames> l(LottieFrames::open(&kFakeLottie, scene, QStringLiteral("ok"),
                                                       LottieFrames::kMaxSide, 0));
    QVERIFY(l);
    QCOMPARE(l->pixels().size(), LottieFrames::kMaxSide * LottieFrames::kMaxSide * 4);
}

void TestStickerAnim::realHugeWebPRefused()
{
    const WebPApi *api = webpApi();
    if (!api)
        QSKIP("LovitWebP.dll is not next to the test (native\\out\\desktop-x64 not built)");
    // Сама библиотека видит заявленное - и только поэтому файл и опасен.
    const QByteArray still = losslessHeader(16383, 16383);
    int width = 0;
    int height = 0;
    QCOMPARE(api->size(reinterpret_cast<const unsigned char *>(still.constData()), still.size(), &width, &height), 1);
    QCOMPARE(width, 16383);
    QCOMPARE(height, 16383);
    QVERIFY(!webpSizeSane(api, still, kMaxWebPPixels));
    QVERIFY(decodeWebP(api, still, 0).isNull());
    QVERIFY(decodeWebP(api, still, 160).isNull());

    const QByteArray anim = animatedHeader(5000, 5000);
    QCOMPARE(api->isAnimated(reinterpret_cast<const unsigned char *>(anim.constData()), anim.size()), 1);
    QCOMPARE(api->size(reinterpret_cast<const unsigned char *>(anim.constData()), anim.size(), &width, &height), 1);
    QCOMPARE(width, 5000);
    QVERIFY(!AnimatedWebP::open(api, anim, 160, 0));
    QVERIFY(decodeWebP(api, anim, 160).isNull());

    // Настоящие маленькие - как прежде.
    QVERIFY(webpSizeSane(api, QByteArray::fromBase64(kStaticWebP), kMaxWebPPixels));
    QVERIFY(!decodeWebP(api, QByteArray::fromBase64(kStaticWebP), 0).isNull());
    std::unique_ptr<AnimatedWebP> a(AnimatedWebP::open(api, QByteArray::fromBase64(kAnimWebP), 160, 0));
    QVERIFY(a);
}

QTEST_GUILESS_MAIN(TestStickerAnim)
#include "tst_stickeranim.moc"
