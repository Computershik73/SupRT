// core/wa/mediastream (+ WaClient::openStream) - видео кусками
// (Core/Media/RemoteStream.cs C#): источник, общий для копий, запас вперёд
// по 512 КБ у каждой копии, обрезка за концом файла, сбой и закрытие.
//
// Источник - двух видов: подделка в памяти (видно каждый кусок, что
// попросили у «сети») и поток поддельного ядра (wa_stream_read заполняет
// буфер узором fake_stream_byte - тест узнаёт каждое место файла), через
// который проходит и открытие (wa_stream_open + wa_stream_info на рабочем
// потоке) и закрытие ушедшему получателю.
//
// Закрытие не ждёт чтения, идущего в ядре: ждущие своей очереди чтения
// отпускаются сразу, поток в ядре закрывает вернувшееся чтение - ровно один
// раз и не во время чтения, - а потоки чтений свободны для следующего ролика.

#include <QtTest/QtTest>

#include <QtCore/QElapsedTimer>
#include <QtCore/QSemaphore>
#include <QtCore/QThread>

#include <memory>
#include <vector>

#include "log/log.h"
#include "support/fake.h"
#include "wa/coreapi.h"
#include "wa/corecall.h"
#include "wa/mediastream.h"
#include "wa/waclient.h"

using namespace wa;

namespace {

// Источник в памяти: байт i - (i * 7) & 0xFF; запоминает каждый запрос,
// дошедший до «ядра».
class MemorySource : public StreamSource
{
public:
    explicit MemorySource(quint64 size) : StreamSource(size, QStringLiteral("video/mp4")), fail_(false) {}

    int readStream(quint64 at, char *buffer, int count, QString *error) override
    {
        QMutexLocker lock(&mutex_);
        requests_.push_back(std::make_pair(at, count));
        if (fail_) {
            if (error)
                *error = QStringLiteral("boom (403)");
            return -1;
        }
        const quint64 left = size() - at;
        const int n = int(qMin(quint64(count), left));
        for (int i = 0; i < n; ++i)
            buffer[i] = byteAt(at + quint64(i));
        return n;
    }

    static char byteAt(quint64 at) { return char((at * 7) & 0xFF); }

    void setFail(bool fail)
    {
        QMutexLocker lock(&mutex_);
        fail_ = fail;
    }

    std::vector<std::pair<quint64, int> > requests() const
    {
        QMutexLocker lock(&mutex_);
        return requests_;
    }

private:
    mutable QMutex mutex_;
    bool fail_;
    std::vector<std::pair<quint64, int> > requests_;
};

// Источник, чьё чтение «в ядре», пока тест не откроет ворота: видно, сколько
// чтений дошло до ядра, сколько раз закрыли и не закрыли ли посреди чтения.
class GateSource : public StreamSource
{
public:
    GateSource() : StreamSource(8 * 1024 * 1024, QStringLiteral("video/mp4")) {}

    QSemaphore entered;     // +1, когда чтение вошло в «ядро»
    QSemaphore gate;        // чтение ждёт здесь
    QAtomicInt inside;
    QAtomicInt reads;
    QAtomicInt closes;
    QAtomicInt closedInsideRead;

protected:
    int readStream(quint64, char *buffer, int count, QString *) override
    {
        inside.ref();
        reads.ref();
        entered.release();
        gate.tryAcquire(1, 10000);
        memset(buffer, 1, size_t(count));
        inside.deref();
        return count;
    }

    void closeStream() override
    {
        if (inside.loadAcquire() != 0)
            closedInsideRead.ref();
        closes.ref();
    }
};

QByteArray expected(quint64 at, int count)
{
    QByteArray out;
    for (int i = 0; i < count; ++i)
        out.append(MemorySource::byteAt(at + quint64(i)));
    return out;
}

QByteArray fakeBytes(quint64 at, int count)
{
    QByteArray out;
    for (int i = 0; i < count; ++i)
        out.append(char(fake_stream_byte(qint64(at) + i)));
    return out;
}

const int kBlock = StreamReader::kBlock;

} // namespace

class TestMediaStream : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();

    void firstReadTakesABlock();
    void nextReadsComeFromWindow();
    void bigReadIsOneRequest();
    void clampedAtEnd();
    void seekAndPosition();
    void failure();
    void closedSourceIsTheEnd();
    void clonesShareSourceNotWindow();
    void dropForgetsWindow();
    void infoParsing();
    void coreStreamReadsAndCloses();
    void openStreamThroughClient();
    void openStreamFails();
    void openStreamForGoneReceiverIsClosed();
    void laneIsAnotherThread();
    void closeDoesNotWaitForRead();
    void closeIdleClosesAtOnce();
    void closingFreesStreamThreads();

private:
    QTemporaryDir dir_;
};

void TestMediaStream::initTestCase()
{
    QString error;
    QVERIFY2(loadCore(&error), qPrintable(error));
    Log::open(dir_.path(), QStringLiteral("0.0.0.1"));
    Log::setDetailed(true);
}

void TestMediaStream::init()
{
    fake::reset();
}

void TestMediaStream::firstReadTakesABlock()
{
    std::shared_ptr<MemorySource> source = std::make_shared<MemorySource>(3 * 1024 * 1024);
    StreamReader reader(source);
    bool failed = true;
    const QByteArray got = reader.read(0, 1000, &failed);
    QVERIFY(!failed);
    QCOMPARE(got, expected(0, 1000));
    QCOMPARE(reader.position(), quint64(1000));
    // Один кусок, с запасом вперёд - 512 КБ.
    QCOMPARE(source->requests().size(), size_t(1));
    QCOMPARE(source->requests()[0].first, quint64(0));
    QCOMPARE(source->requests()[0].second, kBlock);
}

void TestMediaStream::nextReadsComeFromWindow()
{
    std::shared_ptr<MemorySource> source = std::make_shared<MemorySource>(3 * 1024 * 1024);
    StreamReader reader(source);
    bool failed = false;
    reader.read(0, 1000, &failed);
    // Подряд - из запаса, без сети.
    QCOMPARE(reader.read(1000, 64 * 1024, &failed), expected(1000, 64 * 1024));
    // На краю запаса - сколько есть (не больше, чем осталось в куске).
    QCOMPARE(reader.read(kBlock - 100, 1000, &failed), expected(kBlock - 100, 100));
    QCOMPARE(reader.position(), quint64(kBlock));
    QCOMPARE(source->requests().size(), size_t(1));
    // За запасом - новый кусок с этого места.
    QCOMPARE(reader.read(kBlock, 10, &failed), expected(kBlock, 10));
    QCOMPARE(source->requests().size(), size_t(2));
    QCOMPARE(source->requests()[1].first, quint64(kBlock));
    // Назад, до запаса, - тоже новый кусок.
    QCOMPARE(reader.read(10, 10, &failed), expected(10, 10));
    QCOMPARE(source->requests().size(), size_t(3));
}

void TestMediaStream::bigReadIsOneRequest()
{
    std::shared_ptr<MemorySource> source = std::make_shared<MemorySource>(4 * 1024 * 1024);
    StreamReader reader(source);
    bool failed = false;
    const QByteArray got = reader.read(100, 1024 * 1024, &failed);
    QCOMPARE(got.size(), 1024 * 1024);
    QCOMPARE(got, expected(100, 1024 * 1024));
    QCOMPARE(source->requests().size(), size_t(1));
    QCOMPARE(source->requests()[0].second, 1024 * 1024);
}

void TestMediaStream::clampedAtEnd()
{
    std::shared_ptr<MemorySource> source = std::make_shared<MemorySource>(1000);
    StreamReader reader(source);
    bool failed = true;
    // Кусок не длиннее остатка файла, и отдаём не дальше конца.
    QCOMPARE(reader.read(900, 500, &failed), expected(900, 100));
    QVERIFY(!failed);
    QCOMPARE(source->requests()[0].second, 100);
    QCOMPARE(reader.position(), quint64(1000));
    // За концом - пусто, но это не сбой; в сеть не ходим.
    QVERIFY(reader.read(1000, 10, &failed).isEmpty());
    QVERIFY(!failed);
    QVERIFY(reader.read(5000, 10, &failed).isEmpty());
    QVERIFY(reader.read(0, 0, &failed).isEmpty());
    QCOMPARE(source->requests().size(), size_t(1));
}

void TestMediaStream::seekAndPosition()
{
    std::shared_ptr<MemorySource> source = std::make_shared<MemorySource>(10000);
    StreamReader reader(source, 500);
    QCOMPARE(reader.position(), quint64(500));
    reader.seek(7000);
    QCOMPARE(reader.position(), quint64(7000));
    bool failed = false;
    reader.read(7000, 50, &failed);
    QCOMPARE(reader.position(), quint64(7050));
    QCOMPARE(reader.source().get(), static_cast<StreamSource *>(source.get()));
}

void TestMediaStream::failure()
{
    std::shared_ptr<MemorySource> source = std::make_shared<MemorySource>(2 * 1024 * 1024);
    source->setFail(true);
    StreamReader reader(source);
    bool failed = false;
    QVERIFY(reader.read(4096, 100, &failed).isEmpty());
    QVERIFY(failed);
    QCOMPARE(reader.position(), quint64(0));
    QVERIFY(Log::recent().contains(QStringLiteral("[mem] поток: не дали кусок с 4096: boom (403)")));
    // Сеть вернулась - следующее чтение берёт кусок заново.
    source->setFail(false);
    QCOMPARE(reader.read(4096, 100, &failed), expected(4096, 100));
    QVERIFY(!failed);
}

void TestMediaStream::closedSourceIsTheEnd()
{
    std::shared_ptr<MemorySource> source = std::make_shared<MemorySource>(2 * 1024 * 1024);
    StreamReader reader(source);
    bool failed = false;
    reader.read(0, 10, &failed);
    source->close();
    QVERIFY(source->isClosed());
    // Из запаса - ещё можно; за ним - конец, без записи о сбое.
    QCOMPARE(reader.read(10, 10, &failed), expected(10, 10));
    const QString before = Log::recent();
    QVERIFY(reader.read(kBlock + 1, 10, &failed).isEmpty());
    QVERIFY(failed);
    QCOMPARE(Log::recent(), before);
    source->close();    // второй раз - ничего
}

void TestMediaStream::clonesShareSourceNotWindow()
{
    std::shared_ptr<MemorySource> source = std::make_shared<MemorySource>(3 * 1024 * 1024);
    StreamReader a(source);
    StreamReader b(source, 2 * 1024 * 1024);
    bool failed = false;
    QCOMPARE(a.read(0, 100, &failed), expected(0, 100));
    QCOMPARE(b.read(2 * 1024 * 1024, 100, &failed), expected(2 * 1024 * 1024, 100));
    QCOMPARE(a.read(100, 100, &failed), expected(100, 100));      // свой запас
    QCOMPARE(b.read(2 * 1024 * 1024 + 100, 100, &failed), expected(2 * 1024 * 1024 + 100, 100));
    QCOMPARE(source->requests().size(), size_t(2));
    QCOMPARE(a.position(), quint64(200));
    QCOMPARE(b.position(), quint64(2 * 1024 * 1024 + 200));
}

void TestMediaStream::dropForgetsWindow()
{
    std::shared_ptr<MemorySource> source = std::make_shared<MemorySource>(3 * 1024 * 1024);
    StreamReader reader(source);
    bool failed = false;
    reader.read(0, 100, &failed);
    reader.drop();
    reader.read(100, 100, &failed);
    QCOMPARE(source->requests().size(), size_t(2));
}

void TestMediaStream::infoParsing()
{
    std::shared_ptr<StreamSource> s = streamSourceFrom(nullptr, QByteArray("{\"size\":123456,\"mime\":\"video/webm\"}"));
    QCOMPARE(s->size(), quint64(123456));
    QCOMPARE(s->mime(), QStringLiteral("video/webm"));
    // Без типа - video/mp4, как у ядра; без размера (или мусор) - 0.
    s = streamSourceFrom(nullptr, QByteArray("{}"));
    QCOMPARE(s->size(), quint64(0));
    QCOMPARE(s->mime(), QStringLiteral("video/mp4"));
    s = streamSourceFrom(nullptr, QByteArray("not json"));
    QCOMPARE(s->size(), quint64(0));
    s = streamSourceFrom(nullptr, QByteArray("{\"size\":\"77\"}"));
    QCOMPARE(s->size(), quint64(77));
    s = streamSourceFrom(nullptr, QByteArray("{\"size\":-5}"));
    QCOMPARE(s->size(), quint64(0));
    // Источник без потока - закрыт сразу.
    QVERIFY(s->isClosed());
}

void TestMediaStream::coreStreamReadsAndCloses()
{
    fake::answerInt("wa_stream_read", QString(), 1 << 30);
    wa_stream *stream = core().wa_stream_open(nullptr, "c@s.whatsapp.net", "ID1");
    QVERIFY(stream);
    std::shared_ptr<StreamSource> source = streamSourceFrom(stream, QByteArray("{\"size\":2000000}"));
    std::unique_ptr<StreamReader> reader(new StreamReader(source));
    bool failed = false;
    QCOMPARE(reader->read(1234, 4000, &failed), fakeBytes(1234, 4000));
    QCOMPARE(fake::lastCall("wa_stream_read"), QStringLiteral("1234\t524288"));
    // Ошибка ядра - его текст в журнал.
    fake::fail("wa_stream_read", QStringLiteral("900000"), QStringLiteral("media download: HTTP 410"));
    QVERIFY(reader->read(900000, 10, &failed).isEmpty());
    QVERIFY(failed);
    QVERIFY(Log::recent().contains(QStringLiteral("поток: не дали кусок с 900000: media download: HTTP 410")));

    QCOMPARE(fake::count("wa_stream_close"), 0);
    source->close();
    QCOMPARE(fake::count("wa_stream_close"), 1);
    source->close();
    source.reset();
    reader.reset();     // последний, кто держал, - уже закрытый: второго закрытия нет
    QCOMPARE(fake::count("wa_stream_close"), 1);

    // Не закрытый владельцем - закрывается последним, кто его держал.
    wa_stream *second = core().wa_stream_open(nullptr, "c@s.whatsapp.net", "ID2");
    {
        std::shared_ptr<StreamSource> s = streamSourceFrom(second, QByteArray("{\"size\":10}"));
        QVERIFY(!s->isClosed());
    }
    QCOMPARE(fake::count("wa_stream_close"), 2);
}

void TestMediaStream::openStreamThroughClient()
{
    fake::answer("wa_stream_info", QString(), QByteArray("{\"size\":5242880,\"mime\":\"video/mp4\"}"));
    WaClient client;
    QVERIFY(client.start(dir_.path(), WaClient::options(QStringLiteral("Windows"), false, true, true)));
    std::shared_ptr<StreamSource> got;
    QString error = QStringLiteral("unset");
    bool done = false;
    client.openStream(QStringLiteral("79001234567@s.whatsapp.net"), QStringLiteral("3EB0"), &client,
                      [&](const std::shared_ptr<StreamSource> &source, const QString &e) {
        got = source;
        error = e;
        done = true;
    });
    QTRY_VERIFY(done);
    QVERIFY(got);
    QCOMPARE(error, QString());
    QCOMPARE(got->size(), quint64(5242880));
    QCOMPARE(got->mime(), QStringLiteral("video/mp4"));
    QCOMPARE(fake::lastCall("wa_stream_open"), QStringLiteral("79001234567@s.whatsapp.net\t3EB0"));
    QCOMPARE(fake::count("wa_stream_info"), 1);
    // Закрывает получатель - на потоке закрытий.
    closeSource(got);
    QTRY_COMPARE(fake::count("wa_stream_close"), 1);
    closeSource(std::shared_ptr<StreamSource>());      // пустой - ничего
}

void TestMediaStream::openStreamFails()
{
    fake::fail("wa_stream_open", QString(), QStringLiteral("the media size is unknown"));
    WaClient client;
    QVERIFY(client.start(dir_.path(), WaClient::options(QStringLiteral("Windows"), false, true, true)));
    bool done = false;
    std::shared_ptr<StreamSource> got;
    QString error;
    client.openStream(QStringLiteral("c@s.whatsapp.net"), QStringLiteral("X"), &client,
                      [&](const std::shared_ptr<StreamSource> &source, const QString &e) {
        got = source;
        error = e;
        done = true;
    });
    QTRY_VERIFY(done);
    QVERIFY(!got);
    QCOMPARE(error, QStringLiteral("the media size is unknown"));
    QCOMPARE(fake::count("wa_stream_info"), 0);

    // Без клиента ядра - сразу «not connected», через очередь.
    WaClient none;
    done = false;
    none.openStream(QStringLiteral("c"), QStringLiteral("X"), &none,
                    [&](const std::shared_ptr<StreamSource> &source, const QString &e) {
        got = source;
        error = e;
        done = true;
    });
    QVERIFY(!done);
    QTRY_VERIFY(done);
    QVERIFY(!got);
    QVERIFY(error.startsWith(QStringLiteral("not connected")));
}

void TestMediaStream::openStreamForGoneReceiverIsClosed()
{
    WaClient client;
    QVERIFY(client.start(dir_.path(), WaClient::options(QStringLiteral("Windows"), false, true, true)));
    fake_hold("wa_stream_open", 1);
    QScopedPointer<QObject> page(new QObject);
    bool called = false;
    client.openStream(QStringLiteral("c"), QStringLiteral("X"), page.data(),
                      [&](const std::shared_ptr<StreamSource> &, const QString &) { called = true; });
    QTRY_COMPARE(fake_held_calls("wa_stream_open"), 1);
    page.reset();                       // страница ушла раньше ответа
    fake_hold("wa_stream_open", 0);
    QTRY_COMPARE(fake::count("wa_stream_close"), 1);
    QVERIFY(!called);
}

void TestMediaStream::laneIsAnotherThread()
{
    CallLane *lane = streamLane();
    QVERIFY(lane);
    QCOMPARE(streamLane(), lane);
    QThread *ui = QThread::currentThread();
    QAtomicPointer<QThread> worker;
    QAtomicInt ran(0);
    lane->post([&worker, &ran]() {
        worker.storeRelease(QThread::currentThread());
        ran.storeRelease(1);
    });
    QTRY_COMPARE(ran.loadAcquire(), 1);
    QVERIFY(worker.loadAcquire() != ui);
}

void TestMediaStream::closeDoesNotWaitForRead()
{
    std::shared_ptr<GateSource> source = std::make_shared<GateSource>();
    QAtomicInt firstDone(0);
    QAtomicInt secondDone(0);
    QAtomicInt secondGot(-2);
    CallLane lane(QStringLiteral("test-readers"), 2);   // после счётчиков: остановится раньше них
    lane.start();
    lane.post([source, &firstDone]() {
        char buffer[16];
        source->read(0, buffer, 16, nullptr);
        firstDone.storeRelease(1);
    });
    QVERIFY(source->entered.tryAcquire(1, 5000));       // первое - в «ядре»
    lane.post([source, &secondDone, &secondGot]() {
        char buffer[16];
        secondGot.storeRelease(source->read(100, buffer, 16, nullptr));
        secondDone.storeRelease(1);
    });
    QTest::qWait(50);
    QCOMPARE(secondDone.loadAcquire(), 0);              // по одному: второе ждёт
    QCOMPARE(source->reads.loadAcquire(), 1);

    QElapsedTimer clock;
    clock.start();
    source->close();                                    // не ждёт первого
    QVERIFY(clock.elapsed() < 1000);
    QVERIFY(source->isClosed());
    QTRY_COMPARE(secondDone.loadAcquire(), 1);          // ждущее отпущено сразу
    QCOMPARE(secondGot.loadAcquire(), 0);               // «конец»
    QCOMPARE(source->reads.loadAcquire(), 1);           // до ядра не дошло
    QCOMPARE(source->closes.loadAcquire(), 0);          // закроет вернувшееся чтение
    QCOMPARE(firstDone.loadAcquire(), 0);

    source->gate.release();
    QTRY_COMPARE(firstDone.loadAcquire(), 1);
    QCOMPARE(source->closes.loadAcquire(), 1);
    QCOMPARE(source->closedInsideRead.loadAcquire(), 0);
    // Дальше - «конец» без ядра, второе закрытие - ничего.
    char buffer[4];
    QCOMPARE(source->read(0, buffer, 4, nullptr), 0);
    source->close();
    QCOMPARE(source->closes.loadAcquire(), 1);
    QCOMPARE(source->reads.loadAcquire(), 1);
    QVERIFY(lane.stop(2000));
}

void TestMediaStream::closeIdleClosesAtOnce()
{
    // Чтения нет - закрывает сам close(), сразу.
    std::shared_ptr<GateSource> source = std::make_shared<GateSource>();
    source->gate.release();
    char buffer[8];
    QCOMPARE(source->read(0, buffer, 8, nullptr), 8);
    QCOMPARE(source->closes.loadAcquire(), 0);
    source->close();
    QCOMPARE(source->closes.loadAcquire(), 1);
    QVERIFY(source->isClosed());
    QCOMPARE(source->read(0, buffer, 8, nullptr), 0);
    QCOMPARE(source->reads.loadAcquire(), 1);
}

void TestMediaStream::closingFreesStreamThreads()
{
    // Ролик A читает кусок (долго - сеть), вторая копия проигрывателя ждёт
    // своей очереди; страница уходит. Второй поток чтений не должен остаться
    // ждать A: следующему ролику он нужен сразу.
    fake::answerInt("wa_stream_read", QString(), 1 << 30);
    wa_stream *stream = core().wa_stream_open(nullptr, "c@s.whatsapp.net", "A");
    QVERIFY(stream);
    std::shared_ptr<StreamSource> a = streamSourceFrom(stream, QByteArray("{\"size\":4000000}"));
    fake_hold("wa_stream_read", 1);
    QAtomicInt doneA(0);
    QAtomicInt doneClone(0);
    QAtomicInt doneNext(0);
    streamLane()->post([a, &doneA]() {
        StreamReader reader(a);
        bool failed = false;
        reader.read(0, 100, &failed);
        doneA.storeRelease(1);
    });
    QTRY_COMPARE(fake_held_calls("wa_stream_read"), 1);
    streamLane()->post([a, &doneClone]() {
        StreamReader reader(a, 1000000);
        bool failed = false;
        reader.read(1000000, 100, &failed);
        doneClone.storeRelease(1);
    });
    const QString logBefore = Log::recent();
    closeSource(a);
    QTRY_COMPARE(doneClone.loadAcquire(), 1);            // отпущена без ядра
    QCOMPARE(fake::count("wa_stream_read"), 1);
    QCOMPARE(fake::count("wa_stream_close"), 0);         // A ещё в ядре
    streamLane()->post([&doneNext]() { doneNext.storeRelease(1); });
    QTRY_COMPARE(doneNext.loadAcquire(), 1);             // следующему ролику есть поток
    QCOMPARE(doneA.loadAcquire(), 0);

    fake_hold("wa_stream_read", 0);
    QTRY_COMPARE(doneA.loadAcquire(), 1);
    QTRY_COMPARE(fake::count("wa_stream_close"), 1);     // закрыло вернувшееся чтение
    a.reset();
    QTest::qWait(30);
    QCOMPARE(fake::count("wa_stream_close"), 1);
    // Закрытый - не сбой: в журнале про куски ничего нового.
    QVERIFY(!Log::recent().mid(logBefore.size()).contains(QStringLiteral("не дали кусок")));
}

QTEST_GUILESS_MAIN(TestMediaStream)
#include "tst_mediastream.moc"
