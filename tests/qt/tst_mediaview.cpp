// client/mediaview (PhotoPage, VideoPage) и медиа ChatSession (голосовые,
// стикеры, нажатие на фото) против поддельного ядра.
//
// Тексты - дословно из C#: «Фотографию не получить: …», «Загрузка видео…»,
// «Видео не открыть: …», «Видео не воспроизводится: …», «Не воспроизвести».
// Поведение - как в C# там, где оно было: фото и видео качает страница
// просмотра (нажатие на фото само не качает), видео - потоком, а без
// размера или без потока - целиком, GIF по кругу; голосовое opus - через
// WAV ядра, музыка - файлом как есть. И то, чего в C# не было, но без чего
// «одно за раз» не держится: ответ для голосового, которое уже не ждут,
// не играет. Фото и стикеры, которые качаются сами, - в своей очереди:
// нажатое голосовое и видео их не ждут, а после закрытия чата ещё не
// начатые в ядро не идут.

#include <QtTest/QtTest>

#include "chatsession.h"
#include "json/jsonread.h"
#include "log/log.h"
#include "mediaview.h"
#include "messagemodel.h"
#include "session.h"
#include "settings/settings.h"
#include "support/fake.h"
#include "support/testutil.h"
#include "wa/coreapi.h"
#include "wa/corecall.h"
#include "wa/mediastream.h"
#include "wa/waclient.h"

using namespace wa;

namespace {

const char kAnna[] = "79001234567@s.whatsapp.net";

QString anna()
{
    return QLatin1String(kAnna);
}

QJsonObject message(const QString &id, const QString &kind, qint64 ts, const QString &mime = QString())
{
    QJsonObject m;
    m.insert(QStringLiteral("chat"), anna());
    m.insert(QStringLiteral("id"), id);
    m.insert(QStringLiteral("fromMe"), false);
    m.insert(QStringLiteral("sender"), anna());
    m.insert(QStringLiteral("ts"), double(ts));
    m.insert(QStringLiteral("kind"), kind);
    if (!mime.isEmpty()) {
        QJsonObject media;
        media.insert(QStringLiteral("mime"), mime);
        m.insert(QStringLiteral("media"), media);
    }
    return m;
}

} // namespace

class TestMediaView : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();
    void cleanup();

    void photo();
    void photoMessageFails();
    void photoDownloadFails();
    void videoStream();
    void videoWithoutStream();
    void videoUnknownSize();
    void videoFails();
    void playerTexts();
    void closeClosesStream();

    void photoTapDoesNotDownload();
    void voiceOpusThroughWav();
    void voiceMusicAsIs();
    void voiceOnlyTheLastWanted();
    void voiceStoppedIgnoresLateFile();
    void voiceFailure();
    void stickerDownloadsWhenOpen();
    void stickerFailureRemembered();
    void autoDownloadsDoNotHoldUserMedia();
    void closedChatSkipsQueuedDownloads();
    void closedViewerSkipsQueuedDownload();

private:
    WaSession *startSession();
    ChatSession *openAnna(const QJsonArray &newestFirst);
    void goOnline();

    QScopedPointer<QTemporaryDir> dir_;
    QScopedPointer<WaSession> session_;
};

void TestMediaView::initTestCase()
{
    qRegisterMetaType<QVector<int> >("QVector<int>");
    QString error;
    QVERIFY2(loadCore(&error), qPrintable(error));
}

void TestMediaView::init()
{
    fake::reset();
    dir_.reset(new QTemporaryDir);
    QVERIFY(dir_->isValid());
    Log::open(dir_->path(), QStringLiteral("0.2.0.7"));
    Log::setDetailed(true);
}

void TestMediaView::cleanup()
{
    session_.reset();
    Log::flush();
}

WaSession *TestMediaView::startSession()
{
    ::fake_set_registered(1);
    session_.reset(new WaSession);
    session_->setLocalFolder(QDir::toNativeSeparators(dir_->path()));
    session_->setAppVersion(QStringLiteral("0.2.0.7"));
    if (!session_->start())
        return nullptr;
    return session_.data();
}

void TestMediaView::goOnline()
{
    QSignalSpy states(session_->client(), SIGNAL(stateChanged(QString)));
    fake::push(testutil::stateEvent(QStringLiteral("open"), 0, QString()));
    QTRY_VERIFY(session_->client()->isOpen());
}

// Чат Анны с этой страницей переписки; дождаться её - QTRY_COMPARE в тесте
// (в функции, которая возвращает значение, QTRY_* не поставить).
ChatSession *TestMediaView::openAnna(const QJsonArray &newestFirst)
{
    fake::answer("wa_get_messages", fake::key("chat", anna()), newestFirst);
    ChatSession *chat = session_->openChat(anna());
    chat->open();
    return chat;
}

// ----- фото -----

void TestMediaView::photo()
{
    QVERIFY(startSession());
    QJsonObject m = message(QStringLiteral("P1"), QStringLiteral("image"), 100);
    m.insert(QStringLiteral("text"), QStringLiteral("*Море* и _солнце_"));
    fake::answer("wa_get_message", anna() + QStringLiteral("\tP1"), m);
    fake::answer("wa_download_media", anna() + QStringLiteral("\tP1"), QByteArray("C:\\wa\\media\\p1.jpg"));
    QScopedPointer<MediaView> view(session_->createMediaView(anna(), QStringLiteral("P1")));
    QSignalSpy ready(view.data(), SIGNAL(photoReady()));
    QSignalSpy waiting(view.data(), SIGNAL(waitingChanged()));
    QVERIFY(view->waiting());
    view->openPhoto();
    QTRY_COMPARE(ready.count(), 1);
    QCOMPARE(view->caption(), QStringLiteral("Море и солнце"));       // без разметки
    QCOMPARE(view->path(), QStringLiteral("C:\\wa\\media\\p1.jpg"));
    // Кольцо - пока страница не показала картинку.
    QVERIFY(view->waiting());
    QCOMPARE(waiting.count(), 0);
    view->photoShown();
    QVERIFY(!view->waiting());
    QCOMPARE(waiting.count(), 1);
    QCOMPARE(fake::count("wa_stream_open"), 0);
}

void TestMediaView::photoMessageFails()
{
    QVERIFY(startSession());
    fake::fail("wa_get_message", QString(), QStringLiteral("no such message"));
    QScopedPointer<MediaView> view(session_->createMediaView(anna(), QStringLiteral("P2")));
    QSignalSpy ready(view.data(), SIGNAL(photoReady()));
    view->openPhoto();
    QTRY_VERIFY(!view->waiting());
    QCOMPARE(view->caption(), QStringLiteral("Фотографию не получить: no such message"));
    QCOMPARE(ready.count(), 0);
    QCOMPARE(fake::count("wa_download_media"), 0);
}

void TestMediaView::photoDownloadFails()
{
    QVERIFY(startSession());
    QJsonObject m = message(QStringLiteral("P3"), QStringLiteral("image"), 100);
    m.insert(QStringLiteral("text"), QStringLiteral("подпись"));
    fake::answer("wa_get_message", QString(), m);
    fake::fail("wa_download_media", QString(), QStringLiteral("media download: HTTP 404"));
    QScopedPointer<MediaView> view(session_->createMediaView(anna(), QStringLiteral("P3")));
    QSignalSpy ready(view.data(), SIGNAL(photoReady()));
    view->openPhoto();
    QTRY_VERIFY(!view->waiting());
    QCOMPARE(view->caption(), QStringLiteral("Фотографию не получить: media download: HTTP 404"));
    QCOMPARE(ready.count(), 0);
}

// ----- видео -----

void TestMediaView::videoStream()
{
    QVERIFY(startSession());
    fake::answer("wa_get_message", QString(), message(QStringLiteral("V1"), QStringLiteral("gif"), 100));
    fake::answer("wa_stream_info", QString(), QByteArray("{\"size\":3145728,\"mime\":\"video/mp4\"}"));
    QScopedPointer<MediaView> view(session_->createMediaView(anna(), QStringLiteral("V1")));
    QSignalSpy ready(view.data(), SIGNAL(videoReady()));
    view->openVideo();
    QTRY_COMPARE(ready.count(), 1);
    QVERIFY(view->looping());                       // GIF - по кругу
    QVERIFY(view->stream());
    QCOMPARE(view->stream()->size(), quint64(3145728));
    QCOMPARE(view->path(), QString());
    QCOMPARE(view->status(), QString());
    QCOMPARE(fake::count("wa_download_media"), 0);
    QVERIFY(Log::recent().contains(QStringLiteral("[mem] поток открыт: 3145728 байт, video/mp4")));
}

void TestMediaView::videoWithoutStream()
{
    QVERIFY(startSession());
    fake::answer("wa_get_message", QString(), message(QStringLiteral("V2"), QStringLiteral("video"), 100));
    fake::fail("wa_stream_open", QString(), QStringLiteral("the media size is unknown"));
    fake_hold("wa_download_media", 1);
    fake::answer("wa_download_media", QString(), QByteArray("C:\\wa\\media\\v2.mp4"));
    QScopedPointer<MediaView> view(session_->createMediaView(anna(), QStringLiteral("V2")));
    QSignalSpy ready(view.data(), SIGNAL(videoReady()));
    view->openVideo();
    QTRY_COMPARE(fake_held_calls("wa_download_media"), 1);
    QCOMPARE(view->status(), QStringLiteral("Загрузка видео…"));
    QVERIFY(view->waiting());
    fake_hold("wa_download_media", 0);
    QTRY_COMPARE(ready.count(), 1);
    QVERIFY(!view->looping());
    QVERIFY(!view->stream());
    QCOMPARE(view->path(), QStringLiteral("C:\\wa\\media\\v2.mp4"));
    QVERIFY(Log::recent().contains(QStringLiteral("[mem] поток не открыть: the media size is unknown")));
}

void TestMediaView::videoUnknownSize()
{
    QVERIFY(startSession());
    fake::answer("wa_get_message", QString(), message(QStringLiteral("V3"), QStringLiteral("video"), 100));
    fake::answer("wa_download_media", QString(), QByteArray("C:\\wa\\media\\v3.mp4"));
    QScopedPointer<MediaView> view(session_->createMediaView(anna(), QStringLiteral("V3")));
    QSignalSpy ready(view.data(), SIGNAL(videoReady()));
    view->openVideo();
    QTRY_COMPARE(ready.count(), 1);
    // Размер неизвестен ("{}") - кусками не прочитать: поток закрыт, файл целиком.
    QVERIFY(!view->stream());
    QCOMPARE(view->path(), QStringLiteral("C:\\wa\\media\\v3.mp4"));
    QTRY_COMPARE(fake::count("wa_stream_close"), 1);
}

void TestMediaView::videoFails()
{
    QVERIFY(startSession());
    // Сообщения нет - сразу ошибка.
    fake::fail("wa_get_message", QString(), QStringLiteral("no such message"));
    QScopedPointer<MediaView> view(session_->createMediaView(anna(), QStringLiteral("V4")));
    view->openVideo();
    QTRY_VERIFY(!view->waiting());
    QCOMPARE(view->status(), QStringLiteral("Видео не открыть: no such message"));
    QCOMPARE(fake::count("wa_stream_open"), 0);

    // Ни потока, ни файла.
    fake::reset();
    fake::answer("wa_get_message", QString(), message(QStringLiteral("V5"), QStringLiteral("video"), 100));
    fake::fail("wa_stream_open", QString(), QStringLiteral("not connected"));
    fake::fail("wa_download_media", QString(), QStringLiteral("not connected"));
    QScopedPointer<MediaView> second(session_->createMediaView(anna(), QStringLiteral("V5")));
    QSignalSpy ready(second.data(), SIGNAL(videoReady()));
    second->openVideo();
    QTRY_VERIFY(!second->waiting());
    QCOMPARE(second->status(), QStringLiteral("Видео не открыть: not connected"));
    QCOMPARE(ready.count(), 0);
}

void TestMediaView::playerTexts()
{
    QVERIFY(startSession());
    QScopedPointer<MediaView> view(session_->createMediaView(anna(), QStringLiteral("V6")));
    view->playerBuffering(false);
    QVERIFY(!view->waiting());
    view->playerBuffering(true);
    QVERIFY(view->waiting());
    view->playerOpened();
    QVERIFY(!view->waiting());
    QCOMPARE(view->status(), QString());
    view->playerFailed(QStringLiteral("MF_MEDIA_ENGINE_ERR_SRC_NOT_SUPPORTED : HRESULT - 0xC00D36C4"));
    QCOMPARE(view->status(), QStringLiteral("Видео не воспроизводится: MF_MEDIA_ENGINE_ERR_SRC_NOT_SUPPORTED : HRESULT - 0xC00D36C4"));
    QVERIFY(Log::recent().contains(QStringLiteral("[mem] видео: MF_MEDIA_ENGINE_ERR_SRC_NOT_SUPPORTED")));
    view->fileFailed(QStringLiteral("Access is denied."));
    QCOMPARE(view->status(), QStringLiteral("Видео не открыть: Access is denied."));
}

void TestMediaView::closeClosesStream()
{
    QVERIFY(startSession());
    fake::answer("wa_get_message", QString(), message(QStringLiteral("V7"), QStringLiteral("video"), 100));
    fake::answer("wa_stream_info", QString(), QByteArray("{\"size\":1000}"));
    MediaView *view = session_->createMediaView(anna(), QStringLiteral("V7"));
    QSignalSpy ready(view, SIGNAL(videoReady()));
    view->openVideo();
    QTRY_COMPARE(ready.count(), 1);
    std::shared_ptr<StreamSource> kept = view->stream();   // как копия у проигрывателя
    view->close();
    QVERIFY(!view->stream());
    QTRY_COMPARE(fake::count("wa_stream_close"), 1);
    QVERIFY(kept->isClosed());
    view->close();
    delete view;
    kept.reset();
    QTest::qWait(50);
    QCOMPARE(fake::count("wa_stream_close"), 1);
}

// ----- медиа чата -----

void TestMediaView::photoTapDoesNotDownload()
{
    QVERIFY(startSession());
    QJsonArray page;
    page.append(message(QStringLiteral("P1"), QStringLiteral("image"), 100, QStringLiteral("image/jpeg")));
    QScopedPointer<ChatSession> chat(openAnna(page));
    QTRY_COMPARE(chat->messages()->count(), page.size());
    QSignalSpy photo(chat.data(), SIGNAL(photoRequested(QString)));
    chat->openMedia(QStringLiteral("P1"));
    QCOMPARE(photo.count(), 1);
    QCOMPARE(photo.at(0).at(0).toString(), QStringLiteral("P1"));
    QTest::qWait(30);
    QCOMPARE(fake::count("wa_download_media"), 0);      // качает PhotoPage
}

void TestMediaView::voiceOpusThroughWav()
{
    QVERIFY(startSession());
    QJsonArray page;
    page.append(message(QStringLiteral("A2"), QStringLiteral("audio"), 101, QStringLiteral("audio/ogg; codecs=opus")));
    page.append(message(QStringLiteral("A1"), QStringLiteral("ptt"), 100, QStringLiteral("audio/ogg; codecs=opus")));
    QScopedPointer<ChatSession> chat(openAnna(page));
    QTRY_COMPARE(chat->messages()->count(), page.size());
    fake::answer("wa_voice_wav", QString(), QByteArray("C:\\wa\\media\\a1.wav"));
    QSignalSpy ready(chat.data(), SIGNAL(voiceReady(QString,QString,QString)));
    QSignalSpy taps(chat.data(), SIGNAL(voiceRequested(QString)));
    chat->openMedia(QStringLiteral("A1"));
    QCOMPARE(taps.count(), 1);                          // играть или пауза - страница
    chat->prepareVoice(QStringLiteral("A1"));
    QVERIFY(chat->messages()->find(QStringLiteral("A1"))->busy);
    QCOMPARE(chat->voiceWanted(), QStringLiteral("A1"));
    QTRY_COMPARE(ready.count(), 1);
    QCOMPARE(ready.at(0).at(0).toString(), QStringLiteral("A1"));
    QCOMPARE(ready.at(0).at(1).toString(), QStringLiteral("C:\\wa\\media\\a1.wav"));
    QCOMPARE(ready.at(0).at(2).toString(), QStringLiteral("audio/wav"));
    QVERIFY(!chat->messages()->find(QStringLiteral("A1"))->busy);
    QCOMPARE(fake::lastCall("wa_voice_wav"), anna() + QStringLiteral("\tA1"));
    QCOMPARE(fake::count("wa_download_media"), 0);
    // Аудио в ogg - тоже через WAV.
    QVERIFY(ChatSession::isOpus(*chat->messages()->find(QStringLiteral("A2"))));
}

void TestMediaView::voiceMusicAsIs()
{
    QVERIFY(startSession());
    QJsonArray page;
    page.append(message(QStringLiteral("M1"), QStringLiteral("audio"), 100, QStringLiteral("audio/mpeg")));
    QScopedPointer<ChatSession> chat(openAnna(page));
    QTRY_COMPARE(chat->messages()->count(), page.size());
    QVERIFY(!ChatSession::isOpus(*chat->messages()->find(QStringLiteral("M1"))));
    fake::answer("wa_download_media", QString(), QByteArray("C:\\wa\\media\\m1.mp3"));
    QSignalSpy ready(chat.data(), SIGNAL(voiceReady(QString,QString,QString)));
    chat->prepareVoice(QStringLiteral("M1"));
    QTRY_COMPARE(ready.count(), 1);
    QCOMPARE(ready.at(0).at(1).toString(), QStringLiteral("C:\\wa\\media\\m1.mp3"));
    QCOMPARE(ready.at(0).at(2).toString(), QString());      // тип скажет система
    QCOMPARE(fake::count("wa_voice_wav"), 0);
    // Файл музыки - не повод перестраивать пузырь.
    QCOMPARE(chat->messages()->find(QStringLiteral("M1"))->mediaPath, QString());
}

void TestMediaView::voiceOnlyTheLastWanted()
{
    QVERIFY(startSession());
    QJsonArray page;
    page.append(message(QStringLiteral("B"), QStringLiteral("ptt"), 101, QStringLiteral("audio/ogg; codecs=opus")));
    page.append(message(QStringLiteral("A"), QStringLiteral("ptt"), 100, QStringLiteral("audio/ogg; codecs=opus")));
    QScopedPointer<ChatSession> chat(openAnna(page));
    QTRY_COMPARE(chat->messages()->count(), page.size());
    fake::answer("wa_voice_wav", QStringLiteral("\tA"), QByteArray("C:\\a.wav"));
    fake::answer("wa_voice_wav", QStringLiteral("\tB"), QByteArray("C:\\b.wav"));
    fake_hold("wa_voice_wav", 1);
    QSignalSpy ready(chat.data(), SIGNAL(voiceReady(QString,QString,QString)));
    chat->prepareVoice(QStringLiteral("A"));
    chat->prepareVoice(QStringLiteral("B"));            // пока A качалось, нажали B
    QCOMPARE(chat->voiceWanted(), QStringLiteral("B"));
    QTRY_COMPARE(fake_held_calls("wa_voice_wav"), 2);
    fake_hold("wa_voice_wav", 0);
    QTRY_VERIFY(!chat->messages()->find(QStringLiteral("A"))->busy && !chat->messages()->find(QStringLiteral("B"))->busy);
    QTest::qWait(30);
    QCOMPARE(ready.count(), 1);
    QCOMPARE(ready.at(0).at(0).toString(), QStringLiteral("B"));
}

void TestMediaView::voiceStoppedIgnoresLateFile()
{
    QVERIFY(startSession());
    QJsonArray page;
    page.append(message(QStringLiteral("A"), QStringLiteral("ptt"), 100, QStringLiteral("audio/ogg; codecs=opus")));
    QScopedPointer<ChatSession> chat(openAnna(page));
    QTRY_COMPARE(chat->messages()->count(), page.size());
    fake::answer("wa_voice_wav", QString(), QByteArray("C:\\a.wav"));
    fake_hold("wa_voice_wav", 1);
    QSignalSpy ready(chat.data(), SIGNAL(voiceReady(QString,QString,QString)));
    QSignalSpy failed(chat.data(), SIGNAL(failed(QString,QString)));
    chat->prepareVoice(QStringLiteral("A"));
    // Пока качается, второе нажатие ничего не начинает (busy).
    chat->prepareVoice(QStringLiteral("A"));
    QTRY_COMPARE(fake_held_calls("wa_voice_wav"), 1);
    chat->voiceStopped();                               // ушли со страницы
    QCOMPARE(chat->voiceWanted(), QString());
    fake_hold("wa_voice_wav", 0);
    QTRY_VERIFY(!chat->messages()->find(QStringLiteral("A"))->busy);
    QTest::qWait(30);
    QCOMPARE(ready.count(), 0);
    QCOMPARE(failed.count(), 0);
    QCOMPARE(fake::count("wa_voice_wav"), 1);
}

void TestMediaView::voiceFailure()
{
    QVERIFY(startSession());
    QJsonArray page;
    page.append(message(QStringLiteral("A"), QStringLiteral("ptt"), 101, QStringLiteral("audio/ogg; codecs=opus")));
    page.append(message(QStringLiteral("M"), QStringLiteral("audio"), 100, QStringLiteral("audio/mp4")));
    QScopedPointer<ChatSession> chat(openAnna(page));
    QTRY_COMPARE(chat->messages()->count(), page.size());
    fake::fail("wa_voice_wav", QString(), QStringLiteral("not connected: socket closed"));
    fake::fail("wa_download_media", QString(), QStringLiteral("not an Ogg/Opus voice note"));
    QSignalSpy failed(chat.data(), SIGNAL(failed(QString,QString)));
    chat->prepareVoice(QStringLiteral("A"));
    QTRY_COMPARE(failed.count(), 1);
    QCOMPARE(failed.at(0).at(0).toString(), QStringLiteral("Не воспроизвести"));
    QCOMPARE(failed.at(0).at(1).toString(), QStringLiteral("Нет соединения с WhatsApp."));
    QCOMPARE(chat->voiceWanted(), QString());
    chat->prepareVoice(QStringLiteral("M"));
    QTRY_COMPARE(failed.count(), 2);
    QCOMPARE(failed.at(1).at(1).toString(), QStringLiteral("not an Ogg/Opus voice note"));
}

void TestMediaView::stickerDownloadsWhenOpen()
{
    QVERIFY(startSession());
    QJsonArray page;
    page.append(message(QStringLiteral("S1"), QStringLiteral("sticker"), 100, QStringLiteral("image/webp")));
    QScopedPointer<ChatSession> chat(openAnna(page));
    QTRY_COMPARE(chat->messages()->count(), page.size());
    fake::answer("wa_download_media", QString(), QByteArray("C:\\wa\\media\\s1.webp"));
    // Без связи - не качаем (как C#: только при открытом соединении).
    chat->wantMedia(QStringLiteral("S1"));
    QTest::qWait(30);
    QCOMPARE(fake::count("wa_download_media"), 0);
    // Настройка «фото сами» стикеров не касается.
    session_->settings()->setAutoPhotos(false);
    goOnline();
    const int version = chat->messages()->find(QStringLiteral("S1"))->version;
    chat->wantMedia(QStringLiteral("S1"));
    chat->wantMedia(QStringLiteral("S1"));              // пока качается - не второй раз
    QTRY_COMPARE(chat->messages()->find(QStringLiteral("S1"))->mediaPath, QStringLiteral("C:\\wa\\media\\s1.webp"));
    QCOMPARE(fake::count("wa_download_media"), 1);
    // Новая версия строки - пузырь перестроится уже со стикером.
    QVERIFY(chat->messages()->find(QStringLiteral("S1"))->version != version);
    chat->wantMedia(QStringLiteral("S1"));
    QTest::qWait(30);
    QCOMPARE(fake::count("wa_download_media"), 1);
}

void TestMediaView::stickerFailureRemembered()
{
    QVERIFY(startSession());
    QJsonArray page;
    page.append(message(QStringLiteral("S2"), QStringLiteral("sticker"), 100, QStringLiteral("image/webp")));
    goOnline();
    QScopedPointer<ChatSession> chat(openAnna(page));
    QTRY_COMPARE(chat->messages()->count(), page.size());
    fake::fail("wa_download_media", QString(), QStringLiteral("media download: HTTP 410"));
    chat->wantMedia(QStringLiteral("S2"));
    QTRY_COMPARE(fake::count("wa_download_media"), 1);
    QTRY_VERIFY(!chat->messages()->find(QStringLiteral("S2"))->busy);
    QVERIFY(Log::recent().contains(QStringLiteral("[chat] стикер не скачался: media download: HTTP 410")));
    QVERIFY(session_->photoFailed(anna(), QStringLiteral("S2")));
    // И в следующем открытии чата - сам больше не качается (до перезапуска).
    chat.reset();
    QScopedPointer<ChatSession> again(openAnna(page));
    QTRY_COMPARE(again->messages()->count(), page.size());
    again->wantMedia(QStringLiteral("S2"));
    QTest::qWait(30);
    QCOMPARE(fake::count("wa_download_media"), 1);
}

void TestMediaView::autoDownloadsDoNotHoldUserMedia()
{
    // Новый чат: пять стикеров и фото качаются сами (долго - CDN, просьба к
    // телефону), а нажатое голосовое и открытое видео начинаются сразу.
    QVERIFY(startSession());
    QJsonArray page;
    page.append(message(QStringLiteral("V"), QStringLiteral("ptt"), 200, QStringLiteral("audio/ogg; codecs=opus")));
    for (int i = 0; i < 5; ++i)
        page.append(message(QStringLiteral("S%1").arg(i), QStringLiteral("sticker"), 100 - i, QStringLiteral("image/webp")));
    page.append(message(QStringLiteral("P"), QStringLiteral("image"), 50, QStringLiteral("image/jpeg")));
    goOnline();
    QScopedPointer<ChatSession> chat(openAnna(page));
    QTRY_COMPARE(chat->messages()->count(), page.size());
    fake::answer("wa_voice_wav", QString(), QByteArray("C:\\wa\\v.wav"));
    fake::answer("wa_download_media", QString(), QByteArray("C:\\wa\\media\\x.webp"));
    fake_hold("wa_download_media", 1);
    for (int i = 0; i < 5; ++i)
        chat->wantMedia(QStringLiteral("S%1").arg(i));
    chat->wantMedia(QStringLiteral("P"));
    QTRY_COMPARE(fake_held_calls("wa_download_media"), 2);

    QSignalSpy ready(chat.data(), SIGNAL(voiceReady(QString,QString,QString)));
    chat->prepareVoice(QStringLiteral("V"));
    QTRY_COMPARE(ready.count(), 1);
    QCOMPARE(ready.at(0).at(1).toString(), QStringLiteral("C:\\wa\\v.wav"));

    fake::answer("wa_get_message", QString(), message(QStringLiteral("X"), QStringLiteral("video"), 300));
    fake::answer("wa_stream_info", QString(), QByteArray("{\"size\":2000}"));
    QScopedPointer<MediaView> view(session_->createMediaView(anna(), QStringLiteral("X")));
    QSignalSpy video(view.data(), SIGNAL(videoReady()));
    view->openVideo();
    QTRY_COMPARE(video.count(), 1);
    QVERIFY(view->stream());
    QCOMPARE(fake_held_calls("wa_download_media"), 2);      // те всё ещё качаются

    fake_hold("wa_download_media", 0);
    QTRY_COMPARE(chat->messages()->find(QStringLiteral("P"))->mediaPath, QStringLiteral("C:\\wa\\media\\x.webp"));
    QTRY_COMPARE(fake::count("wa_download_media"), 6);
    view->close();
}

void TestMediaView::closedChatSkipsQueuedDownloads()
{
    // Ушли из чата, пока его стикеры ждали очереди: начатые доходят, не
    // начатые в ядро не идут - следующий чат (или просмотр) их не ждёт.
    QVERIFY(startSession());
    QJsonArray page;
    for (int i = 0; i < 6; ++i)
        page.append(message(QStringLiteral("S%1").arg(i), QStringLiteral("sticker"), 100 - i, QStringLiteral("image/webp")));
    goOnline();
    QPointer<ChatSession> chat(openAnna(page));
    QTRY_COMPARE(chat->messages()->count(), page.size());
    fake::answer("wa_download_media", QString(), QByteArray("C:\\wa\\media\\s.webp"));
    fake_hold("wa_download_media", 1);
    for (int i = 0; i < 6; ++i)
        chat->wantMedia(QStringLiteral("S%1").arg(i));
    QTRY_COMPARE(fake_held_calls("wa_download_media"), 2);
    chat->close();
    chat->release();                    // ничего не отправляется - удалится
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(!chat);
    fake_hold("wa_download_media", 0);
    QTest::qWait(150);
    QCOMPARE(fake::count("wa_download_media"), 2);
    // Неудачными они не записаны: при следующем открытии качаются снова.
    QVERIFY(!session_->photoFailed(anna(), QStringLiteral("S5")));
    QScopedPointer<ChatSession> again(openAnna(page));
    QTRY_COMPARE(again->messages()->count(), page.size());
    again->wantMedia(QStringLiteral("S5"));
    QTRY_COMPARE(again->messages()->find(QStringLiteral("S5"))->mediaPath, QStringLiteral("C:\\wa\\media\\s.webp"));
    QCOMPARE(fake::count("wa_download_media"), 3);
}

void TestMediaView::closedViewerSkipsQueuedDownload()
{
    // Два ролика без потока качаются целиком и заняли очередь вложений;
    // третье открытое ушли смотреть, пока его скачивание ждало, - в ядро оно
    // не идёт (и нажатое после него не ждёт).
    QVERIFY(startSession());
    fake::answer("wa_get_message", QString(), message(QStringLiteral("V"), QStringLiteral("video"), 100));
    fake::fail("wa_stream_open", QString(), QStringLiteral("the media size is unknown"));
    fake::answer("wa_download_media", QString(), QByteArray("C:\\wa\\media\\v.mp4"));
    fake_hold("wa_download_media", 1);
    QScopedPointer<MediaView> a(session_->createMediaView(anna(), QStringLiteral("A")));
    QScopedPointer<MediaView> b(session_->createMediaView(anna(), QStringLiteral("B")));
    a->openVideo();
    b->openVideo();
    QTRY_COMPARE(fake_held_calls("wa_download_media"), 2);
    QScopedPointer<MediaView> c(session_->createMediaView(anna(), QStringLiteral("C")));
    QSignalSpy ready(c.data(), SIGNAL(photoReady()));
    c->openPhoto();
    QTRY_COMPARE(fake::count("wa_get_message"), 3);
    QTest::qWait(50);                   // ответ дошёл, скачивание - в очереди
    c->close();
    fake_hold("wa_download_media", 0);
    QTest::qWait(150);
    QCOMPARE(fake::count("wa_download_media"), 2);
    QCOMPARE(ready.count(), 0);
    a->close();
    b->close();
}

QTEST_GUILESS_MAIN(TestMediaView)
#include "tst_mediaview.moc"
