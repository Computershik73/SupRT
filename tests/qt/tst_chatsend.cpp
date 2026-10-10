// Отправка вложений и голосовых из чата (client/chatsession: beginAttachment,
// beginVoice, sendMedia, mediaFailed, release, запись голосового) и имена
// папки исходящих (core/media/outbox) - против поддельного ядра.
//
// Сверяется с C#-приложением (ChatPage.SendPickedAsync, SendRecordingAsync,
// OnMicPressed/Moved/Released, ShowRecordTip; Core/Media/Outbox.cs):
//   * вид по расширению, подпись - только у фото и видео, из строки ввода;
//   * запрос wa_send_media - те же ключи, что клал Json.Builder (и пустые);
//   * WAV - через wa_voice_encode в Ogg рядом, WAV удаляется; M4A - как есть;
//   * тексты ошибок, панели записи и подсказки - дословно;
//   * 110 точек влево - отмена, короче секунды - подсказка на 1,8 с.
// Отличия от C# (записаны в chatsession.h): длина M4A - записанная, а не 0;
// пока подпись в пути, «отправить» выключено; страница, уходя, отдаёт чат
// release(), и начатое доотправляется - вложение, текст, правка, удаление.
// Как в C# (статический Say()), неудача после ухода страницы всё равно
// говорится: сигналом приложения WaSession::failed, а не чата.
//
// Этап «действия» (ядро отвечает строкой «ещё не ушло», отправляет само):
// строка ввода свободна сразу, порядок держит очередь отправки, неудача
// приходит потом событием - пузырь «не отправлено» и «повторить отправку»
// (ревью: только когда ядро может - resendable; его отказ - по-русски);
// правка - первой, файлы полосы ждут; правка не держит строку ввода.
//
// ui2 (Sup EmojiStickerPanel, ConversationPage sendSticker, messageview
// progress): вкладка стикеров панели - wa_get_stickers при открытии, снова
// по событию stickers (пока открыта), подсказка, когда пусто; стикер -
// wa_send_sticker {"chat","path","quotedId"}, строка «ещё не ушло» сразу,
// цитата - у стикера, отказ ядра - диалог и цитата обратно; ход передачи -
// роль progress по событию progress, «✕» - wa_cancel_transfer, остановленная
// загрузка - «повторить» без диалога, остановленная выгрузка - «отправка
// отменена» и «повторить отправку».
//
// Ревью ui2: подсказка «пусто» уходит, когда список стикеров стал непустым;
// стикер уходит только касанием (у сетки нет ItemClick - Enter и пробел на
// панели с фокусом ничего не отправляют: проверяется по ChatPage.xaml);
// остановленная загрузка голосового - без диалога, и пометка «остановлено»
// не остаётся; «✕» альбома останавливает и его фото, что ещё ждут очереди
// (отозваны - в ядро не идут).

#include <QtTest/QtTest>

#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QRegularExpression>
#include <QtCore/QSet>
#include <QtCore/QTemporaryDir>
#include <QtCore/QXmlStreamReader>

#include "attachmentmodel.h"
#include "chatsession.h"
#include "json/jsonread.h"
#include "log/log.h"
#include "media/outbox.h"
#include "messagemodel.h"
#include "session.h"
#include "stickermodel.h"
#include "support/fake.h"
#include "support/testutil.h"
#include "text/formats.h"
#include "wa/coreapi.h"
#include "wa/waclient.h"

using namespace wa;

class TestChatSend : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();
    void cleanup();

    void outboxNames();
    void attachmentKind_data();
    void attachmentKind();
    void photoWithCaption();
    void videoRequest();
    void documentWithoutCaption();
    void replyQuoted();
    void sendFails();
    void copyFails();
    void voiceWav();
    void voiceEncodeFails();
    void voiceM4a();
    void releaseWaitsForPending();
    void releaseIdleDeletes();
    void closedIgnoresEvents();
    void textFailsOnOpenPage();
    void textSendOutlivesPage();
    void editOutlivesPage();
    void deleteOutlivesPage();
    void mediaFailureAfterLeaving();
    void recordPanel();
    void recordReleasedBeforeStart();
    void recordCancelledBySwipe();
    void recordTooShortShowsTip();
    void recordSend();
    void recordDenied();
    // ui1: несколько файлов разом (полоса вложений), правка без изменений
    void severalFilesCaptionFirst();
    void replyTextThenFiles();
    void sendWaitsForCopies();
    void removeAttachmentDeletesCopy();
    void attachmentCopyFails();
    void closeDropsCopies();
    void editUnchangedNotSent();
    // этап «действия»: строка «ещё не ушло» сразу, неудача потом, «повторить»
    void pendingRowAtOnce();
    void laterFailureAndResend();
    void menuActionsByState();
    void editAppliedBeforeStrip();
    void editFailsBackAsEdit();
    void editDoesNotHoldComposer();
    void batchOrderWithVoiceBetween();
    void textFailureKeepsNewDraft();
    // ui2: стикеры, ход передач и «✕»
    void stickerPanelLoads();
    void stickerRequest();
    void stickerRefused();
    void downloadProgressAndCancel();
    void uploadCancelled();
    // ревью ui2
    void stickerHintGoesWhenFilled();
    void stickerPanelPointerOnly();
    void voiceDownloadCancelled();
    void albumCancelStopsQueued();

private:
    ChatSession *openChat();
    // Своё текстовое сообщение id в ленте открытого чата (событием ядра).
    bool addOwnText(ChatSession *c, const QString &id, const QString &text);
    QJsonObject sentMessage(const QString &id, const QString &kind, const QString &text) const;
    // Событие ядра о сообщении открытого чата - и дождаться его пачки.
    bool pushMessage(const QString &type, const QJsonObject &m);
    // Событие ядра (progress, state, …) - и дождаться его пачки.
    bool pushEvent(const QJsonObject &e);
    bool pushProgress(const QString &id, double done, double total);
    QString outbox() const;
    QString touch(const QString &name) const;

    QScopedPointer<QTemporaryDir> dir_;
    QScopedPointer<WaSession> session_;
    QPointer<ChatSession> chat_;
};

namespace {

const char *const kChat = "79001234567@s.whatsapp.net";

QString chatJid()
{
    return QLatin1String(kChat);
}

QStringList presences()
{
    return fake::calls("wa_send_presence");
}

} // namespace

void TestChatSend::initTestCase()
{
    qRegisterMetaType<QVector<int> >("QVector<int>");
    QString error;
    QVERIFY2(loadCore(&error), qPrintable(error));
}

void TestChatSend::init()
{
    fake::reset();
    dir_.reset(new QTemporaryDir);
    QVERIFY(dir_->isValid());
    Log::open(dir_->path(), QStringLiteral("0.2.0.7"));
    Log::setDetailed(true);
    ::fake_set_registered(1);
    session_.reset(new WaSession);
    session_->setLocalFolder(QDir::toNativeSeparators(dir_->path()));
    session_->setAppVersion(QStringLiteral("0.2.0.7"));
    QVERIFY(session_->start());
    QVERIFY(QDir().mkpath(outbox()));
}

void TestChatSend::cleanup()
{
    delete chat_.data();
    session_.reset();
    Log::flush();
}

ChatSession *TestChatSend::openChat()
{
    chat_ = session_->openChat(chatJid());
    return chat_.data();
}

bool TestChatSend::addOwnText(ChatSession *c, const QString &id, const QString &text)
{
    QJsonObject m = sentMessage(id, QStringLiteral("text"), text);
    m.insert(QStringLiteral("ts"), double(QDateTime::currentMSecsSinceEpoch() / 1000));
    QJsonObject e = testutil::event(QStringLiteral("message"));
    e.insert(QStringLiteral("chat"), chatJid());
    e.insert(QStringLiteral("message"), m);
    const int before = c->messages()->count();
    fake::push(e);
    QElapsedTimer clock;
    clock.start();
    while (c->messages()->count() == before && clock.elapsed() < 5000)
        QTest::qWait(10);
    return c->messages()->find(id) != nullptr;
}

QJsonObject TestChatSend::sentMessage(const QString &id, const QString &kind, const QString &text) const
{
    QJsonObject m;
    m.insert(QStringLiteral("chat"), chatJid());
    m.insert(QStringLiteral("id"), id);
    m.insert(QStringLiteral("fromMe"), true);
    m.insert(QStringLiteral("ts"), 1727280000.0);
    m.insert(QStringLiteral("kind"), kind);
    if (!text.isEmpty())
        m.insert(QStringLiteral("text"), text);
    m.insert(QStringLiteral("status"), 1);
    return m;
}

QString TestChatSend::outbox() const
{
    return media::outboxFolder(QDir::toNativeSeparators(dir_->path()));
}

// Файл в папке исходящих (будто его туда скопировала страница).
QString TestChatSend::touch(const QString &name) const
{
    const QString path = QDir::toNativeSeparators(outbox() + QLatin1Char('/') + name);
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return QString();
    f.write("RIFF....WAVE");
    return path;
}

// ----- имена папки исходящих -----

void TestChatSend::outboxNames()
{
    QCOMPARE(media::outboxFolder(QStringLiteral("C:\\Data\\LocalState")),
             QStringLiteral("C:\\Data\\LocalState\\wa\\outbox"));

    const QRegularExpression shape(QStringLiteral("^[0-9a-f]{12}\\.jpg$"));
    QSet<QString> seen;
    for (int i = 0; i < 200; ++i) {
        const QString name = media::outboxName(QStringLiteral(".JPG"));
        QVERIFY2(shape.match(name).hasMatch(), qPrintable(name));
        seen.insert(name);
    }
    QCOMPARE(seen.size(), 200);
    QVERIFY(QRegularExpression(QStringLiteral("^[0-9a-f]{12}$")).match(media::outboxName(QString())).hasMatch());

    const QString sibling = media::outboxSibling(QStringLiteral("C:\\x\\wa\\outbox\\0123456789ab.wav"),
                                                 QStringLiteral(".ogg"));
    QVERIFY2(QRegularExpression(QStringLiteral("^C:\\\\x\\\\wa\\\\outbox\\\\[0-9a-f]{12}\\.ogg$")).match(sibling).hasMatch(),
             qPrintable(sibling));
    QVERIFY(!sibling.endsWith(QStringLiteral("0123456789ab.ogg")));
}

// ----- вид вложения -----

void TestChatSend::attachmentKind_data()
{
    QTest::addColumn<QString>("name");
    QTest::addColumn<bool>("asDocument");
    QTest::addColumn<QString>("kind");

    QTest::newRow("jpg") << "IMG_0001.jpg" << false << "image";
    QTest::newRow("JPEG") << "IMG_0001.JPEG" << false << "image";
    QTest::newRow("png") << "a.png" << false << "image";
    QTest::newRow("gif") << "a.gif" << false << "image";
    QTest::newRow("mp4") << "WP_20150101.mp4" << false << "video";
    QTest::newRow("MOV") << "clip.MOV" << false << "video";
    QTest::newRow("3gp") << "clip.3gp" << false << "video";
    QTest::newRow("avi") << "clip.avi" << false << "video";
    QTest::newRow("wmv") << "clip.wmv" << false << "video";
    QTest::newRow("webp") << "sticker.webp" << false << "document";
    QTest::newRow("pdf") << "report.pdf" << false << "document";
    QTest::newRow("no extension") << "README" << false << "document";
    QTest::newRow("two dots") << "photo.jpg.zip" << false << "document";
    QTest::newRow("jpg as file") << "IMG_0001.jpg" << true << "document";
    QTest::newRow("mp4 as file") << "clip.mp4" << true << "document";
}

void TestChatSend::attachmentKind()
{
    QFETCH(QString, name);
    QFETCH(bool, asDocument);
    QFETCH(QString, kind);
    QCOMPARE(ChatSession::attachmentKind(name, asDocument), kind);
}

// ----- вложения -----

void TestChatSend::photoWithCaption()
{
    ChatSession *c = openChat();
    c->setDraft(QStringLiteral("  Смотри, что нашёл  "));
    QVERIFY(c->canSend());
    QSignalSpy loading(c, SIGNAL(loadingChanged()));
    QSignalSpy failed(c, SIGNAL(failed(QString, QString)));

    OutgoingMedia m = c->beginAttachment(QStringLiteral("IMG_0001.JPG"), false);
    QCOMPARE(m.kind, QStringLiteral("image"));
    QCOMPARE(m.caption, QStringLiteral("Смотри, что нашёл"));
    QCOMPARE(m.fileName, QStringLiteral("IMG_0001.JPG"));
    QCOMPARE(m.failure, QStringLiteral("Вложение не отправилось"));
    QVERIFY(c->loading());                          // полоса - уже с выбора
    QVERIFY(!c->canSend());                         // подпись в пути - «отправить» выключено
    QCOMPARE(fake::count("wa_send_media"), 0);

    fake::answer("wa_send_media", QString(), sentMessage(QStringLiteral("OUT1"), QStringLiteral("image"),
                                                         QStringLiteral("Смотри, что нашёл")));
    m.path = outbox() + QStringLiteral("\\0123456789ab.jpg");
    m.mime = QStringLiteral("image/jpeg");
    c->sendMedia(m);
    QTRY_VERIFY(!c->loading());

    const QJsonObject q = fake::lastRequest("wa_send_media");
    QCOMPARE(q.keys(), QStringList() << "caption" << "chat" << "fileName" << "kind" << "mime" << "path" << "quotedId");
    QCOMPARE(q.value(QStringLiteral("chat")).toString(), chatJid());
    QCOMPARE(q.value(QStringLiteral("kind")).toString(), QStringLiteral("image"));
    QCOMPARE(q.value(QStringLiteral("path")).toString(), m.path);
    QCOMPARE(q.value(QStringLiteral("caption")).toString(), QStringLiteral("Смотри, что нашёл"));
    QCOMPARE(q.value(QStringLiteral("fileName")).toString(), QStringLiteral("IMG_0001.JPG"));
    QCOMPARE(q.value(QStringLiteral("mime")).toString(), QStringLiteral("image/jpeg"));
    QCOMPARE(q.value(QStringLiteral("quotedId")).toString(), QString());

    // Удача: подпись ушла из строки ввода, сообщение - в ленте.
    QCOMPARE(c->draft(), QString());
    QVERIFY(!c->canSend());
    QCOMPARE(c->messages()->count(), 1);
    QCOMPARE(c->messages()->at(0).id, QStringLiteral("OUT1"));
    QCOMPARE(failed.count(), 0);
    QCOMPARE(loading.count(), 2);                   // включилась и выключилась - один раз
    c->setDraft(QStringLiteral("дальше"));
    QVERIFY(c->canSend());
}

void TestChatSend::videoRequest()
{
    ChatSession *c = openChat();
    c->setDraft(QStringLiteral("видео"));
    OutgoingMedia m = c->beginAttachment(QStringLiteral("clip.mp4"), false);
    QCOMPARE(m.kind, QStringLiteral("video"));
    QCOMPARE(m.caption, QStringLiteral("видео"));
    m.path = outbox() + QStringLiteral("\\aaaaaaaaaaaa.mp4");
    m.mime = QStringLiteral("video/mp4");
    m.seconds = 42;
    m.width = 640;
    m.height = 360;
    m.thumbPath = outbox() + QStringLiteral("\\bbbbbbbbbbbb.jpg");
    c->sendMedia(m);
    QTRY_VERIFY(!c->loading());

    const QJsonObject q = fake::lastRequest("wa_send_media");
    QCOMPARE(q.value(QStringLiteral("kind")).toString(), QStringLiteral("video"));
    QCOMPARE(q.value(QStringLiteral("seconds")).toInt(), 42);
    QCOMPARE(q.value(QStringLiteral("width")).toInt(), 640);
    QCOMPARE(q.value(QStringLiteral("height")).toInt(), 360);
    QCOMPARE(q.value(QStringLiteral("thumbPath")).toString(), m.thumbPath);
    // Числа - цифрами, не 4.2e+1: ядро читает их как целые.
    QVERIFY(fake::lastCall("wa_send_media").contains(QStringLiteral("\"seconds\":42")));
    // Ответ ядра пуст ("{}"): ленту не трогаем, а подпись всё равно ушла.
    QCOMPARE(c->messages()->count(), 0);
    QCOMPARE(c->draft(), QString());

    // Превью не вышло - без thumbPath, остальное то же.
    OutgoingMedia bare = c->beginAttachment(QStringLiteral("clip.wmv"), false);
    bare.path = outbox() + QStringLiteral("\\cccccccccccc.wmv");
    c->sendMedia(bare);
    QTRY_VERIFY(!c->loading());
    QVERIFY(!fake::lastRequest("wa_send_media").contains(QStringLiteral("thumbPath")));
}

void TestChatSend::documentWithoutCaption()
{
    ChatSession *c = openChat();
    c->setDraft(QStringLiteral("это не подпись"));
    OutgoingMedia m = c->beginAttachment(QStringLiteral("отчёт.pdf"), true);
    QCOMPARE(m.kind, QStringLiteral("document"));
    QCOMPARE(m.caption, QString());
    QVERIFY(c->canSend());                          // текст в строке ввода - не подпись
    m.path = outbox() + QStringLiteral("\\dddddddddddd.pdf");
    m.mime = QStringLiteral("application/pdf");
    c->sendMedia(m);
    QTRY_VERIFY(!c->loading());
    const QJsonObject q = fake::lastRequest("wa_send_media");
    QCOMPARE(q.value(QStringLiteral("kind")).toString(), QStringLiteral("document"));
    QCOMPARE(q.value(QStringLiteral("caption")).toString(), QString());
    QCOMPARE(q.value(QStringLiteral("fileName")).toString(), QStringLiteral("отчёт.pdf"));
    QVERIFY(!q.contains(QStringLiteral("seconds")));
    QCOMPARE(c->draft(), QStringLiteral("это не подпись"));      // без подписи строку не трогаем

    // Фото «файлом» - документ без подписи.
    OutgoingMedia photo = c->beginAttachment(QStringLiteral("IMG.jpg"), true);
    QCOMPARE(photo.kind, QStringLiteral("document"));
    QCOMPARE(photo.caption, QString());
    c->mediaFailed(photo, QStringLiteral("x"));
}

void TestChatSend::replyQuoted()
{
    ChatSession *c = openChat();
    QJsonArray page;
    QJsonObject incoming = sentMessage(QStringLiteral("IN1"), QStringLiteral("text"), QStringLiteral("Пришли фото"));
    incoming.insert(QStringLiteral("fromMe"), false);
    incoming.insert(QStringLiteral("sender"), chatJid());
    incoming.insert(QStringLiteral("senderName"), QStringLiteral("Иван"));
    page.append(incoming);
    c->messages()->reset(page);
    c->startReply(QStringLiteral("IN1"));
    QVERIFY(c->replying());

    OutgoingMedia m = c->beginAttachment(QStringLiteral("IMG.png"), false);
    QCOMPARE(m.quotedId, QStringLiteral("IN1"));
    QCOMPARE(m.caption, QString());                 // строка ввода пуста
    QVERIFY(c->replying());                         // ответ закрывается удачей, не началом
    m.path = outbox() + QStringLiteral("\\eeeeeeeeeeee.png");
    c->sendMedia(m);
    QTRY_VERIFY(!c->loading());
    QCOMPARE(fake::lastRequest("wa_send_media").value(QStringLiteral("quotedId")).toString(), QStringLiteral("IN1"));
    QVERIFY(!c->replying());
}

void TestChatSend::sendFails()
{
    ChatSession *c = openChat();
    c->setDraft(QStringLiteral("подпись"));
    QSignalSpy failed(c, SIGNAL(failed(QString, QString)));
    fake::fail("wa_send_media", QString(), QStringLiteral("not connected"));
    OutgoingMedia m = c->beginAttachment(QStringLiteral("a.jpg"), false);
    m.path = outbox() + QStringLiteral("\\ffffffffffff.jpg");
    c->sendMedia(m);
    QTRY_COMPARE(failed.count(), 1);
    QCOMPARE(failed.at(0).at(0).toString(), QStringLiteral("Вложение не отправилось"));
    QCOMPARE(failed.at(0).at(1).toString(), QStringLiteral("Нет соединения с WhatsApp."));
    QVERIFY(!c->loading());
    QCOMPARE(c->draft(), QStringLiteral("подпись"));       // подпись остаётся
    QVERIFY(c->canSend());
    QVERIFY(Log::recent().contains(QStringLiteral("[chat] ОШИБКА Вложение не отправилось — not connected")));

    // Другая ошибка ядра - её текст как есть.
    fake::fail("wa_send_media", QString(), QStringLiteral("media upload failed: 413"));
    OutgoingMedia big = c->beginAttachment(QStringLiteral("big.mp4"), false);
    big.path = outbox() + QStringLiteral("\\111111111111.mp4");
    c->sendMedia(big);
    QTRY_COMPARE(failed.count(), 2);
    QCOMPARE(failed.at(1).at(1).toString(), QStringLiteral("media upload failed: 413"));
}

void TestChatSend::copyFails()
{
    ChatSession *c = openChat();
    c->setDraft(QStringLiteral("подпись"));
    QSignalSpy failed(c, SIGNAL(failed(QString, QString)));
    OutgoingMedia m = c->beginAttachment(QStringLiteral("a.mp4"), false);
    QVERIFY(!c->canSend());
    c->mediaFailed(m, QStringLiteral("Access is denied."));
    QCOMPARE(failed.count(), 1);
    QCOMPARE(failed.at(0).at(0).toString(), QStringLiteral("Вложение не отправилось"));
    QCOMPARE(failed.at(0).at(1).toString(), QStringLiteral("Access is denied."));
    QVERIFY(!c->loading());
    QVERIFY(c->canSend());
    QCOMPARE(fake::count("wa_send_media"), 0);
}

// ----- голосовые -----

void TestChatSend::voiceWav()
{
    ChatSession *c = openChat();
    c->setDraft(QStringLiteral("недописанное"));
    const QString wav = touch(QStringLiteral("0123456789ab.wav"));
    QVERIFY(QFile::exists(wav));
    QJsonObject encoded;
    encoded.insert(QStringLiteral("seconds"), 7);
    encoded.insert(QStringLiteral("waveform"), QStringLiteral("AAECAwQ="));
    fake::answer("wa_voice_encode", QString(), encoded);
    fake::answer("wa_send_media", QString(), sentMessage(QStringLiteral("PTT1"), QStringLiteral("ptt"), QString()));

    OutgoingMedia m = c->beginVoice(7300);
    QCOMPARE(m.kind, QStringLiteral("ptt"));
    QCOMPARE(m.caption, QString());
    QCOMPARE(m.failure, QStringLiteral("Голосовое не отправилось"));
    QVERIFY(c->loading());
    QVERIFY(c->canSend());                          // у голосового подписи нет
    m.path = wav;
    m.wav = true;
    c->sendMedia(m);
    QTRY_VERIFY(!c->loading());

    // WAV -> Ogg рядом, в той же папке, новым именем.
    const QStringList encode = fake::lastCall("wa_voice_encode").split(QLatin1Char('\t'));
    QCOMPARE(encode.size(), 2);
    QCOMPARE(encode.at(0), wav);
    QVERIFY2(QRegularExpression(QStringLiteral("^") + QRegularExpression::escape(outbox())
                                + QStringLiteral("\\\\[0-9a-f]{12}\\.ogg$")).match(encode.at(1)).hasMatch(),
             qPrintable(encode.at(1)));
    QVERIFY(!QFile::exists(wav));                   // запись больше не нужна

    const QJsonObject q = fake::lastRequest("wa_send_media");
    QCOMPARE(q.keys(), QStringList() << "chat" << "kind" << "mime" << "path" << "quotedId" << "seconds" << "waveform");
    QCOMPARE(q.value(QStringLiteral("kind")).toString(), QStringLiteral("ptt"));
    QCOMPARE(q.value(QStringLiteral("path")).toString(), encode.at(1));
    QCOMPARE(q.value(QStringLiteral("mime")).toString(), QStringLiteral("audio/ogg; codecs=opus"));
    QCOMPARE(q.value(QStringLiteral("seconds")).toInt(), 7);
    QCOMPARE(q.value(QStringLiteral("waveform")).toString(), QStringLiteral("AAECAwQ="));
    QCOMPARE(c->messages()->count(), 1);
    QCOMPARE(c->draft(), QStringLiteral("недописанное"));    // голосовое строку ввода не трогает
}

void TestChatSend::voiceEncodeFails()
{
    ChatSession *c = openChat();
    QSignalSpy failed(c, SIGNAL(failed(QString, QString)));
    const QString wav = touch(QStringLiteral("aaaaaaaaaaaa.wav"));
    // Без правила подделка отвечает «fake: no encoder».
    OutgoingMedia m = c->beginVoice(2000);
    m.path = wav;
    m.wav = true;
    c->sendMedia(m);
    QTRY_COMPARE(failed.count(), 1);
    QCOMPARE(failed.at(0).at(0).toString(), QStringLiteral("Голосовое не отправилось"));
    QCOMPARE(failed.at(0).at(1).toString(), QStringLiteral("fake: no encoder"));
    QVERIFY(!c->loading());
    QCOMPARE(fake::count("wa_send_media"), 0);
    QVERIFY(QFile::exists(wav));                    // как в C#: не перекодировалось - не удаляем
}

void TestChatSend::voiceM4a()
{
    ChatSession *c = openChat();
    const QString m4a = touch(QStringLiteral("bbbbbbbbbbbb.m4a"));
    OutgoingMedia m = c->beginVoice(2600);
    m.path = m4a;
    m.wav = false;
    c->sendMedia(m);
    QTRY_VERIFY(!c->loading());
    QCOMPARE(fake::count("wa_voice_encode"), 0);
    const QJsonObject q = fake::lastRequest("wa_send_media");
    QCOMPARE(q.value(QStringLiteral("kind")).toString(), QStringLiteral("ptt"));
    QCOMPARE(q.value(QStringLiteral("path")).toString(), m4a);
    QCOMPARE(q.value(QStringLiteral("mime")).toString(), QStringLiteral("audio/mp4"));
    QCOMPARE(q.value(QStringLiteral("seconds")).toInt(), 3);     // 2,6 с - округлённо
    QVERIFY(!q.contains(QStringLiteral("waveform")));
    QVERIFY(QFile::exists(m4a));                    // это и есть отправленный файл
}

// ----- страница ушла -----

void TestChatSend::releaseWaitsForPending()
{
    ChatSession *c = openChat();
    ::fake_hold("wa_send_media", 1);
    OutgoingMedia m = c->beginAttachment(QStringLiteral("a.jpg"), false);
    m.path = outbox() + QStringLiteral("\\222222222222.jpg");
    c->sendMedia(m);
    QTRY_COMPARE(::fake_held_calls("wa_send_media"), 1);
    c->close();
    c->release();
    QTest::qWait(50);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(chat_);                                 // ждёт ответа ядра
    ::fake_hold("wa_send_media", 0);
    QTRY_VERIFY(!chat_);                            // ответ пришёл - удалился сам
}

void TestChatSend::releaseIdleDeletes()
{
    ChatSession *c = openChat();
    c->close();
    c->release();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(!chat_);
}

void TestChatSend::closedIgnoresEvents()
{
    // Закрытый чат, который ещё доотправляет вложение, не отмечает прочитанным
    // и не правит ленту по событиям ядра.
    ChatSession *c = openChat();
    QJsonObject incoming = sentMessage(QStringLiteral("IN9"), QStringLiteral("text"), QStringLiteral("Ты тут?"));
    incoming.insert(QStringLiteral("fromMe"), false);
    incoming.insert(QStringLiteral("sender"), chatJid());
    QJsonObject e = testutil::event(QStringLiteral("message"));
    e.insert(QStringLiteral("chat"), chatJid());
    e.insert(QStringLiteral("message"), incoming);
    e.insert(QStringLiteral("notify"), true);

    QSignalSpy batch(session_->client(), SIGNAL(batchDone()));
    fake::push(e);
    QTRY_VERIFY(batch.count() >= 1);
    QCOMPARE(c->messages()->count(), 1);            // открытый - принимает
    QTRY_COMPARE_WITH_TIMEOUT(fake::count("wa_mark_read"), 1, 3000);

    ::fake_hold("wa_send_media", 1);
    OutgoingMedia m = c->beginAttachment(QStringLiteral("a.jpg"), false);
    m.path = outbox() + QStringLiteral("\\333333333333.jpg");
    c->sendMedia(m);
    QTRY_COMPARE(::fake_held_calls("wa_send_media"), 1);
    c->close();
    c->release();

    incoming.insert(QStringLiteral("id"), QStringLiteral("IN10"));
    e.insert(QStringLiteral("message"), incoming);
    batch.clear();
    fake::push(e);
    QTRY_VERIFY(batch.count() >= 1);
    QTest::qWait(1500);                             // дольше таймера «прочитано»
    QVERIFY(chat_);
    QCOMPARE(c->messages()->count(), 1);
    QCOMPARE(fake::count("wa_mark_read"), 1);
    ::fake_hold("wa_send_media", 0);
    QTRY_VERIFY(!chat_);
}

void TestChatSend::textFailsOnOpenPage()
{
    // Страница на месте: неудача - ей (сигнал чата), текст - обратно в строку.
    ChatSession *c = openChat();
    QSignalSpy pageFailed(c, SIGNAL(failed(QString, QString)));
    QSignalSpy appFailed(session_.data(), SIGNAL(failed(QString, QString)));
    fake::fail("wa_send_text", QString(), QStringLiteral("not connected"));
    c->setDraft(QStringLiteral("Привет"));
    c->send();
    QCOMPARE(c->draft(), QString());
    QTRY_COMPARE(pageFailed.count(), 1);
    QCOMPARE(pageFailed.at(0).at(0).toString(), QStringLiteral("Не отправилось"));
    QCOMPARE(pageFailed.at(0).at(1).toString(), QStringLiteral("Нет соединения с WhatsApp."));
    QCOMPARE(appFailed.count(), 0);
    QCOMPARE(c->draft(), QStringLiteral("Привет"));
    QVERIFY(c->canSend());
}

void TestChatSend::textSendOutlivesPage()
{
    // Нажали «отправить» и сразу «назад»: чат ждёт ответа ядра, а неудача
    // приходит диалогом приложения - страницы уже нет.
    ChatSession *c = openChat();
    QSignalSpy pageFailed(c, SIGNAL(failed(QString, QString)));
    QSignalSpy appFailed(session_.data(), SIGNAL(failed(QString, QString)));
    fake::fail("wa_send_text", QString(), QStringLiteral("not connected"));
    ::fake_hold("wa_send_text", 1);
    c->setDraft(QStringLiteral("Привет"));
    c->send();
    QTRY_COMPARE(::fake_held_calls("wa_send_text"), 1);
    c->close();
    c->release();
    QTest::qWait(50);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(chat_);                                 // ждёт ответа ядра
    ::fake_hold("wa_send_text", 0);
    QTRY_VERIFY(!chat_);                            // ответ пришёл - удалился сам
    QCOMPARE(pageFailed.count(), 0);
    QCOMPARE(appFailed.count(), 1);
    QCOMPARE(appFailed.at(0).at(0).toString(), QStringLiteral("Не отправилось"));
    QCOMPARE(appFailed.at(0).at(1).toString(), QStringLiteral("Нет соединения с WhatsApp."));
    QVERIFY(Log::recent().contains(QStringLiteral("[chat] ОШИБКА Не отправилось — not connected")));

    // Удача после ухода - ни диалога, ни ленты закрытого чата.
    c = openChat();
    fake::answer("wa_send_text", QString(), sentMessage(QStringLiteral("T2"), QStringLiteral("text"),
                                                        QStringLiteral("второе")));
    ::fake_hold("wa_send_text", 1);
    c->setDraft(QStringLiteral("второе"));
    c->send();
    QTRY_COMPARE(::fake_held_calls("wa_send_text"), 1);
    c->close();
    c->release();
    ::fake_hold("wa_send_text", 0);
    QTRY_VERIFY(!chat_);
    QCOMPARE(appFailed.count(), 1);
}

void TestChatSend::editOutlivesPage()
{
    ChatSession *c = openChat();
    QVERIFY(addOwnText(c, QStringLiteral("E1"), QStringLiteral("опечатка")));
    QSignalSpy appFailed(session_.data(), SIGNAL(failed(QString, QString)));
    c->startEdit(QStringLiteral("E1"));
    QCOMPARE(c->draft(), QStringLiteral("опечатка"));
    c->setDraft(QStringLiteral("без опечатки"));
    fake::fail("wa_edit_message", QString(), QStringLiteral("message too old"));
    ::fake_hold("wa_edit_message", 1);
    c->send();
    QTRY_COMPARE(::fake_held_calls("wa_edit_message"), 1);
    QCOMPARE(fake::lastRequest("wa_edit_message").value(QStringLiteral("text")).toString(),
             QStringLiteral("без опечатки"));
    c->close();
    c->release();
    QTest::qWait(50);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(chat_);
    ::fake_hold("wa_edit_message", 0);
    QTRY_VERIFY(!chat_);
    QCOMPARE(appFailed.count(), 1);
    QCOMPARE(appFailed.at(0).at(0).toString(), QStringLiteral("Не отправилось"));
    QCOMPARE(appFailed.at(0).at(1).toString(), QStringLiteral("message too old"));
}

void TestChatSend::deleteOutlivesPage()
{
    ChatSession *c = openChat();
    QVERIFY(addOwnText(c, QStringLiteral("D1"), QStringLiteral("лишнее")));
    QSignalSpy appFailed(session_.data(), SIGNAL(failed(QString, QString)));
    fake::fail("wa_delete_message", QString(), QStringLiteral("not connected"));
    ::fake_hold("wa_delete_message", 1);
    c->deleteMessage(QStringLiteral("D1"), true);
    QTRY_COMPARE(::fake_held_calls("wa_delete_message"), 1);
    c->close();
    c->release();
    QTest::qWait(50);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(chat_);
    ::fake_hold("wa_delete_message", 0);
    QTRY_VERIFY(!chat_);
    QCOMPARE(appFailed.count(), 1);
    QCOMPARE(appFailed.at(0).at(0).toString(), QStringLiteral("Не удалилось"));
    QCOMPARE(appFailed.at(0).at(1).toString(), QStringLiteral("Нет соединения с WhatsApp."));
}

void TestChatSend::mediaFailureAfterLeaving()
{
    // Видео выгружалось, человек ушёл из чата, выгрузка сорвалась: диалог
    // приложения, а не тишина. Так же - сбой до ядра (копия файла).
    ChatSession *c = openChat();
    QSignalSpy pageFailed(c, SIGNAL(failed(QString, QString)));
    QSignalSpy appFailed(session_.data(), SIGNAL(failed(QString, QString)));
    fake::fail("wa_send_media", QString(), QStringLiteral("media upload failed: 500"));
    ::fake_hold("wa_send_media", 1);
    OutgoingMedia video = c->beginAttachment(QStringLiteral("clip.mp4"), false);
    video.path = outbox() + QStringLiteral("\\444444444444.mp4");
    c->sendMedia(video);
    OutgoingMedia doc = c->beginAttachment(QStringLiteral("report.pdf"), false);
    QTRY_COMPARE(::fake_held_calls("wa_send_media"), 1);
    c->close();
    c->release();
    c->mediaFailed(doc, QStringLiteral("Access is denied."));
    QCOMPARE(appFailed.count(), 1);
    QCOMPARE(appFailed.at(0).at(0).toString(), QStringLiteral("Вложение не отправилось"));
    QCOMPARE(appFailed.at(0).at(1).toString(), QStringLiteral("Access is denied."));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(chat_);                                 // видео ещё в пути
    ::fake_hold("wa_send_media", 0);
    QTRY_VERIFY(!chat_);
    QCOMPARE(appFailed.count(), 2);
    QCOMPARE(appFailed.at(1).at(0).toString(), QStringLiteral("Вложение не отправилось"));
    QCOMPARE(appFailed.at(1).at(1).toString(), QStringLiteral("media upload failed: 500"));
    QCOMPARE(pageFailed.count(), 0);
}

// ----- запись голосового -----

void TestChatSend::recordPanel()
{
    ChatSession *c = openChat();
    QVERIFY(!c->recordShown());
    QVERIFY(!c->recordActive());
    QSignalSpy changed(c, SIGNAL(recordChanged()));
    c->recordPressed();
    QVERIFY(c->recordShown());
    QVERIFY(c->recordActive());
    QCOMPARE(c->recordTime(), QStringLiteral("0:00"));
    QCOMPARE(c->recordHint(), QStringLiteral("‹ проведите, чтобы отменить"));
    QVERIFY(changed.count() >= 1);
    QCOMPARE(fake::count("wa_send_presence"), 0);   // «записывает» - когда микрофон завёлся

    c->recordStarted();
    QTRY_VERIFY(presences().contains(chatJid() + QStringLiteral("\trecording")));
    QTRY_COMPARE_WITH_TIMEOUT(c->recordTime(), QStringLiteral("0:01"), 3000);
}

void TestChatSend::recordReleasedBeforeStart()
{
    ChatSession *c = openChat();
    c->recordPressed();
    qint64 recorded = -1;
    QCOMPARE(c->recordReleased(&recorded), ChatSession::RecordNotStarted);
    QCOMPARE(recorded, qint64(0));
    QVERIFY(!c->recordShown());
    QVERIFY(!c->recordActive());
    QTRY_VERIFY(presences().contains(chatJid() + QStringLiteral("\tpaused")));
    // Завёлся уже после - чат его не принимает.
    c->recordStarted();
    QVERIFY(!c->recordShown());
    QTest::qWait(50);
    QVERIFY(!presences().contains(chatJid() + QStringLiteral("\trecording")));
}

void TestChatSend::recordCancelledBySwipe()
{
    ChatSession *c = openChat();
    c->recordPressed();
    c->recordStarted();
    c->recordMoved(60);
    QCOMPARE(c->recordHint(), QStringLiteral("‹ проведите, чтобы отменить"));
    c->recordMoved(-200);                           // вправо - не в счёт
    c->recordMoved(110);                            // ровно 110 - ещё нет
    QCOMPARE(c->recordHint(), QStringLiteral("‹ проведите, чтобы отменить"));
    c->recordMoved(111);
    QCOMPARE(c->recordHint(), QStringLiteral("отменено"));
    c->recordMoved(0);                              // вернули палец - отмена остаётся
    QCOMPARE(c->recordHint(), QStringLiteral("отменено"));
    QTest::qWait(1100);
    qint64 recorded = 0;
    QCOMPARE(c->recordReleased(&recorded), ChatSession::RecordCancelled);
    QVERIFY(recorded >= 1000);
    QVERIFY(!c->recordShown());

    // Новое нажатие - без старой отмены.
    c->recordPressed();
    QCOMPARE(c->recordHint(), QStringLiteral("‹ проведите, чтобы отменить"));
}

void TestChatSend::recordTooShortShowsTip()
{
    ChatSession *c = openChat();
    c->recordPressed();
    c->recordStarted();
    qint64 recorded = 0;
    QCOMPARE(c->recordReleased(&recorded), ChatSession::RecordTooShort);
    QVERIFY(recorded < 1000);
    QVERIFY(c->recordShown());                      // подсказка - на месте строки ввода
    QVERIFY(!c->recordActive());
    QCOMPARE(c->recordTime(), QString());
    QCOMPARE(c->recordHint(), QStringLiteral("держите, чтобы записать, отпустите — отправить"));
    QTest::qWait(1500);
    QVERIFY(c->recordShown());
    QTRY_VERIFY_WITH_TIMEOUT(!c->recordShown(), 1500);  // 1,8 с - и прочь

    // Снова держат во время подсказки - подсказка панель не закроет.
    c->recordPressed();
    c->recordStarted();
    QCOMPARE(c->recordReleased(&recorded), ChatSession::RecordTooShort);
    QTest::qWait(1000);
    c->recordPressed();
    QTest::qWait(1200);                             // старая подсказка истекла бы здесь
    QVERIFY(c->recordShown());
    QVERIFY(c->recordActive());
    QCOMPARE(c->recordHint(), QStringLiteral("‹ проведите, чтобы отменить"));
}

void TestChatSend::recordSend()
{
    ChatSession *c = openChat();
    c->recordPressed();
    c->recordStarted();
    QTest::qWait(1050);
    qint64 recorded = 0;
    QCOMPARE(c->recordReleased(&recorded), ChatSession::RecordSend);
    QVERIFY(recorded >= 1000);
    QVERIFY(recorded < 5000);
    QVERIFY(!c->recordShown());
    QVERIFY(!c->recordActive());
    QTRY_VERIFY(presences().contains(chatJid() + QStringLiteral("\tpaused")));
}

void TestChatSend::recordDenied()
{
    ChatSession *c = openChat();
    QSignalSpy failed(c, SIGNAL(failed(QString, QString)));
    c->recordPressed();
    c->recordFailed(QStringLiteral("Access is denied."), true);
    QVERIFY(!c->recordShown());
    QVERIFY(!c->recordActive());
    QCOMPARE(failed.count(), 1);
    QCOMPARE(failed.at(0).at(0).toString(), QStringLiteral("Не записать голосовое"));
    QCOMPARE(failed.at(0).at(1).toString(),
             QStringLiteral("Приложению не дали микрофон. Разрешите его в настройках конфиденциальности."));
    QVERIFY(Log::recent().contains(QStringLiteral("[chat] ОШИБКА запись голосового — Access is denied.")));

    c->recordPressed();
    c->recordFailed(QStringLiteral("No capture devices are available."), false);
    QCOMPARE(failed.at(1).at(1).toString(), QStringLiteral("No capture devices are available."));
}

// ===== ui1: несколько файлов разом (Sup ConversationPage: attachments) =====

void TestChatSend::severalFilesCaptionFirst()
{
    // Каждый - своим сообщением, по порядку и по одному; текст - подписью
    // первого (любого вида, как у Sup).
    ChatSession *c = openChat();
    QSignalSpy shown(c, SIGNAL(attachmentsChanged()));
    QCOMPARE(c->inputPlaceholder(), QStringLiteral("сообщение"));
    const QString a1 = c->addAttachment(QStringLiteral("report.pdf"), QStringLiteral("application/pdf"), false);
    const QString a2 = c->addAttachment(QStringLiteral("IMG_1.jpg"), QStringLiteral("image/jpeg"), false);
    const QString a3 = c->addAttachment(QStringLiteral("clip.mp4"), QStringLiteral("video/mp4"), false);
    QCOMPARE(shown.count(), 3);
    QVERIFY(c->attachmentsShown());
    QCOMPARE(c->inputPlaceholder(), QStringLiteral("подпись"));
    QCOMPARE(c->attachments()->count(), 3);
    QVERIFY(a1 != a2 && a2 != a3);
    const QString p1 = touch(QStringLiteral("111111111111.pdf"));
    const QString p2 = touch(QStringLiteral("222222222222.jpg"));
    const QString p3 = touch(QStringLiteral("333333333333.mp4"));
    const QString t3 = touch(QStringLiteral("444444444444.jpg"));
    c->attachmentReady(a1, p1, QString(), 0, 0, 0);
    c->attachmentReady(a2, p2, QString(), 0, 1600, 1200);
    c->attachmentReady(a3, p3, t3, 42, 640, 360);
    c->setDraft(QStringLiteral("  вот всё  "));
    QVERIFY(c->canSend());

    for (int i = 1; i <= 3; ++i)
        fake::answer("wa_send_media", fake::key("path", i == 1 ? p1 : i == 2 ? p2 : p3).replace(QStringLiteral("\\"), QStringLiteral("\\\\")),
                     sentMessage(QStringLiteral("OUT%1").arg(i), i == 1 ? QStringLiteral("document")
                                                                         : i == 2 ? QStringLiteral("image")
                                                                                  : QStringLiteral("video"),
                                 QString()));
    ::fake_hold("wa_send_media", 1);
    c->send();
    // Полоса - сразу пуста, «отправить» выключено, пока подпись в пути.
    QVERIFY(!c->attachmentsShown());
    QVERIFY(!c->canSend());
    QVERIFY(c->loading());
    QTRY_COMPARE(::fake_held_calls("wa_send_media"), 1);
    QTest::qWait(50);
    QCOMPARE(::fake_held_calls("wa_send_media"), 1);     // по одному: второе ждёт ответа на первое
    ::fake_hold("wa_send_media", 0);
    QTRY_COMPARE(fake::count("wa_send_media"), 3);
    QTRY_VERIFY(!c->loading());

    const QStringList calls = fake::calls("wa_send_media");
    const QJsonObject q1 = QJsonDocument::fromJson(calls.at(0).toUtf8()).object();
    const QJsonObject q2 = QJsonDocument::fromJson(calls.at(1).toUtf8()).object();
    const QJsonObject q3 = QJsonDocument::fromJson(calls.at(2).toUtf8()).object();
    QCOMPARE(json::str(q1, "kind"), QStringLiteral("document"));
    QCOMPARE(json::str(q1, "caption"), QStringLiteral("вот всё"));
    QCOMPARE(json::str(q1, "path"), p1);
    QCOMPARE(json::str(q1, "fileName"), QStringLiteral("report.pdf"));
    QCOMPARE(json::str(q1, "mime"), QStringLiteral("application/pdf"));
    QCOMPARE(json::str(q2, "kind"), QStringLiteral("image"));
    QCOMPARE(json::str(q2, "caption"), QString());
    QCOMPARE(json::str(q3, "kind"), QStringLiteral("video"));
    QCOMPARE(json::num(q3, "seconds"), qint64(42));
    QCOMPARE(json::num(q3, "width"), qint64(640));
    QCOMPARE(json::str(q3, "thumbPath"), t3);
    // Подпись ушла из строки ввода; все три - в ленте, по порядку.
    QCOMPARE(c->draft(), QString());
    QCOMPARE(c->messages()->count(), 3);
    QCOMPARE(c->inputPlaceholder(), QStringLiteral("сообщение"));
}

void TestChatSend::replyTextThenFiles()
{
    // Sup: ответ с текстом - сначала текст (с цитатой), потом файлы без неё.
    ChatSession *c = openChat();
    QVERIFY(addOwnText(c, QStringLiteral("Q1"), QStringLiteral("вопрос")));
    c->startReply(QStringLiteral("Q1"));
    QVERIFY(c->replying());
    const QString a1 = c->addAttachment(QStringLiteral("IMG_1.jpg"), QStringLiteral("image/jpeg"), false);
    c->attachmentReady(a1, touch(QStringLiteral("555555555555.jpg")), QString(), 0, 0, 0);
    c->setDraft(QStringLiteral("ответ"));
    fake::answer("wa_send_text", QString(), sentMessage(QStringLiteral("T1"), QStringLiteral("text"), QStringLiteral("ответ")));
    ::fake_hold("wa_send_text", 1);
    c->send();
    QVERIFY(!c->replying());
    QCOMPARE(c->draft(), QString());
    QTRY_COMPARE(::fake_held_calls("wa_send_text"), 1);
    QTest::qWait(30);
    QCOMPARE(fake::count("wa_send_media"), 0);       // файлы - после текста
    ::fake_hold("wa_send_text", 0);
    QTRY_COMPARE(fake::count("wa_send_media"), 1);
    const QJsonObject text = fake::lastRequest("wa_send_text");
    QCOMPARE(json::str(text, "quotedId"), QStringLiteral("Q1"));
    QCOMPARE(json::str(text, "text"), QStringLiteral("ответ"));
    const QJsonObject file = fake::lastRequest("wa_send_media");
    QCOMPARE(json::str(file, "quotedId"), QString());
    QCOMPARE(json::str(file, "caption"), QString());
    QTRY_VERIFY(!c->loading());

    // Ответ без текста - цитата у первого файла.
    c->startReply(QStringLiteral("Q1"));
    const QString a2 = c->addAttachment(QStringLiteral("IMG_2.jpg"), QStringLiteral("image/jpeg"), false);
    c->attachmentReady(a2, touch(QStringLiteral("666666666666.jpg")), QString(), 0, 0, 0);
    c->send();
    QTRY_COMPARE(fake::count("wa_send_media"), 2);
    QCOMPARE(json::str(fake::lastRequest("wa_send_media"), "quotedId"), QStringLiteral("Q1"));
    QCOMPARE(fake::count("wa_send_text"), 1);
    QTRY_VERIFY(!c->replying());
}

void TestChatSend::sendWaitsForCopies()
{
    // Копия в папку исходящих ещё идёт - «отправить» выключено.
    ChatSession *c = openChat();
    QSignalSpy canSend(c, SIGNAL(canSendChanged()));
    const QString a1 = c->addAttachment(QStringLiteral("IMG_1.jpg"), QStringLiteral("image/jpeg"), false);
    const QString a2 = c->addAttachment(QStringLiteral("IMG_2.jpg"), QStringLiteral("image/jpeg"), false);
    QVERIFY(!c->canSend());
    c->setDraft(QStringLiteral("подпись"));
    QVERIFY(!c->canSend());
    c->attachmentReady(a1, touch(QStringLiteral("777777777777.jpg")), QString(), 0, 0, 0);
    QVERIFY(!c->canSend());
    c->send();                                       // не готово - ничего
    QTest::qWait(30);
    QCOMPARE(fake::count("wa_send_media"), 0);
    QVERIFY(c->attachmentsShown());
    c->attachmentReady(a2, touch(QStringLiteral("888888888888.jpg")), QString(), 0, 0, 0);
    QVERIFY(c->canSend());
    QVERIFY(canSend.count() >= 4);
    // Плитка: у фото - само фото, кольца больше нет.
    AttachmentModel *m = c->attachments();
    QCOMPARE(m->data(m->index(1), m->roleNames().key("thumb")).toString(), m->rows().at(1).path);
    QCOMPARE(m->data(m->index(1), m->roleNames().key("busy")).toBool(), false);
}

void TestChatSend::removeAttachmentDeletesCopy()
{
    ChatSession *c = openChat();
    const QString a1 = c->addAttachment(QStringLiteral("clip.mp4"), QStringLiteral("video/mp4"), false);
    const QString a2 = c->addAttachment(QStringLiteral("IMG_2.jpg"), QStringLiteral("image/jpeg"), false);
    const QString video = touch(QStringLiteral("999999999999.mp4"));
    const QString thumb = touch(QStringLiteral("aaaaaaaaaaa1.jpg"));
    c->attachmentReady(a1, video, thumb, 5, 320, 240);
    c->removeAttachment(a1);
    QVERIFY(!QFile::exists(video));
    QVERIFY(!QFile::exists(thumb));
    QCOMPARE(c->attachments()->count(), 1);
    QVERIFY(!c->canSend());                          // второе ещё копируется
    // Убрали, пока копировалось: пришедшая копия не нужна.
    c->removeAttachment(a2);
    QVERIFY(!c->attachmentsShown());
    const QString late = touch(QStringLiteral("aaaaaaaaaaa2.jpg"));
    c->attachmentReady(a2, late, QString(), 0, 0, 0);
    QVERIFY(!QFile::exists(late));
    QVERIFY(!c->attachmentsShown());
    c->removeAttachment(QStringLiteral("a999"));      // нет такого - ничего
}

void TestChatSend::attachmentCopyFails()
{
    ChatSession *c = openChat();
    QSignalSpy failed(c, SIGNAL(failed(QString, QString)));
    const QString a1 = c->addAttachment(QStringLiteral("big.mkv"), QString(), false);
    c->attachmentFailed(a1, QStringLiteral("There is not enough space on the disk."));
    QCOMPARE(failed.count(), 1);
    QCOMPARE(failed.at(0).at(0).toString(), QStringLiteral("Файл не добавить"));
    QCOMPARE(failed.at(0).at(1).toString(), QStringLiteral("There is not enough space on the disk."));
    QVERIFY(!c->attachmentsShown());
    c->attachmentFailed(a1, QStringLiteral("again"));  // уже убран - молча
    QCOMPARE(failed.count(), 1);
}

void TestChatSend::closeDropsCopies()
{
    // Выбрали и ушли со страницы: копии в папке исходящих не остаются.
    ChatSession *c = openChat();
    const QString a1 = c->addAttachment(QStringLiteral("IMG_1.jpg"), QStringLiteral("image/jpeg"), false);
    const QString path = touch(QStringLiteral("bbbbbbbbbbb1.jpg"));
    c->attachmentReady(a1, path, QString(), 0, 0, 0);
    c->close();
    QVERIFY(!QFile::exists(path));
    QVERIFY(!c->attachmentsShown());
}

void TestChatSend::editUnchangedNotSent()
{
    // Sup: правка без изменений не уходит - «изм.» на том же тексте не нужно.
    ChatSession *c = openChat();
    QVERIFY(addOwnText(c, QStringLiteral("E1"), QStringLiteral("как есть")));
    c->startEdit(QStringLiteral("E1"));
    QVERIFY(c->replying());
    c->setDraft(QStringLiteral("как есть  "));
    c->send();
    QVERIFY(!c->replying());
    QCOMPARE(c->draft(), QString());
    QTest::qWait(30);
    QCOMPARE(fake::count("wa_edit_message"), 0);
    // Изменённая - уходит.
    c->startEdit(QStringLiteral("E1"));
    c->setDraft(QStringLiteral("как надо"));
    fake::answerInt("wa_edit_message", QString(), 1);
    c->send();
    QTRY_COMPARE(fake::count("wa_edit_message"), 1);
}

// ===== отправка с ядром этапа «действия»: строка «ещё не ушло» сразу =====

bool TestChatSend::pushMessage(const QString &type, const QJsonObject &m)
{
    QJsonObject e = testutil::event(type);
    e.insert(QStringLiteral("chat"), chatJid());
    e.insert(QStringLiteral("message"), m);
    QSignalSpy batch(session_->client(), SIGNAL(batchDone()));
    fake::push(e);
    QElapsedTimer clock;
    clock.start();
    while (batch.count() == 0 && clock.elapsed() < 5000)
        QTest::qWait(10);
    return batch.count() > 0;
}

bool TestChatSend::pushEvent(const QJsonObject &e)
{
    QSignalSpy batch(session_->client(), SIGNAL(batchDone()));
    fake::push(e);
    QElapsedTimer clock;
    clock.start();
    while (batch.count() == 0 && clock.elapsed() < 5000)
        QTest::qWait(10);
    return batch.count() > 0;
}

bool TestChatSend::pushProgress(const QString &id, double done, double total)
{
    QJsonObject e = testutil::event(QStringLiteral("progress"));
    e.insert(QStringLiteral("chat"), chatJid());
    e.insert(QStringLiteral("id"), id);
    e.insert(QStringLiteral("done"), done);
    e.insert(QStringLiteral("total"), total);
    return pushEvent(e);
}

void TestChatSend::pendingRowAtOnce()
{
    // Ответ ядра - строка «ещё не ушло» (часы), и то же сообщение событием:
    // одна строка. Строка ввода свободна сразу: второе сообщение можно
    // отправить, не дожидаясь ответа на первое, - очередь отправки одна и в
    // один поток, так что ушли они по порядку.
    ChatSession *c = openChat();
    QJsonObject first = sentMessage(QStringLiteral("3EB0F1"), QStringLiteral("text"), QStringLiteral("Привет"));
    first.insert(QStringLiteral("seq"), 7.0);
    QJsonObject second = sentMessage(QStringLiteral("3EB01A"), QStringLiteral("text"), QStringLiteral("Как дела?"));
    second.insert(QStringLiteral("seq"), 8.0);
    fake::answer("wa_send_text", fake::key("text", QStringLiteral("Привет")), first);
    fake::answer("wa_send_text", fake::key("text", QStringLiteral("Как дела?")), second);
    ::fake_hold("wa_send_text", 1);
    c->setDraft(QStringLiteral("Привет"));
    c->send();
    QCOMPARE(c->draft(), QString());
    c->setDraft(QStringLiteral("Как дела?"));
    QVERIFY(c->canSend());                          // не ждёт ответа на первое
    c->send();
    QCOMPARE(c->draft(), QString());
    QTRY_COMPARE(::fake_held_calls("wa_send_text"), 1);
    QTest::qWait(50);
    QCOMPARE(::fake_held_calls("wa_send_text"), 1);   // второе - за первым
    ::fake_hold("wa_send_text", 0);
    QTRY_COMPARE(c->messages()->count(), 2);
    const QStringList calls = fake::calls("wa_send_text");
    QCOMPARE(calls.size(), 2);
    QCOMPARE(json::str(QJsonDocument::fromJson(calls.at(0).toUtf8()).object(), "text"), QStringLiteral("Привет"));
    QCOMPARE(json::str(QJsonDocument::fromJson(calls.at(1).toUtf8()).object(), "text"), QStringLiteral("Как дела?"));
    // Одной секунды, «меньший» id второго - всё равно по приходу (seq).
    QCOMPARE(c->messages()->at(0).id, QStringLiteral("3EB0F1"));
    QCOMPARE(c->messages()->at(1).id, QStringLiteral("3EB01A"));
    MessageModel *m = c->messages();
    QCOMPARE(m->data(m->index(0), MessageModel::TicksRole).toString(), QString(QChar(0x25F7)));   // часы
    // Событие о той же строке - та же строка.
    QVERIFY(pushMessage(QStringLiteral("message"), first));
    QCOMPARE(c->messages()->count(), 2);
    // Ушло: сервер принял - галочка на месте.
    first.insert(QStringLiteral("status"), 2);
    QVERIFY(pushMessage(QStringLiteral("message_update"), first));
    QCOMPARE(m->data(m->index(0), MessageModel::TicksRole).toString(), QString(QChar(0x2713)));
}

void TestChatSend::laterFailureAndResend()
{
    // Неудача выгрузки или отказ сервера приходят потом - message_update со
    // status 0 и sendError: пузырь «не отправлено», в меню - «повторить
    // отправку» первым, без ответа, реакции, пересылки.
    ChatSession *c = openChat();
    QVERIFY(addOwnText(c, QStringLiteral("F1"), QStringLiteral("текст")));
    QStringList normal = c->menuActions(QStringLiteral("F1"));
    QVERIFY(!normal.contains(QStringLiteral("resend")));
    QVERIFY(normal.contains(QStringLiteral("reply")));
    QJsonObject refused = sentMessage(QStringLiteral("F1"), QStringLiteral("text"), QStringLiteral("текст"));
    refused.insert(QStringLiteral("ts"), double(QDateTime::currentMSecsSinceEpoch() / 1000));
    refused.insert(QStringLiteral("status"), 0);
    refused.insert(QStringLiteral("sendError"), QStringLiteral("479"));
    refused.insert(QStringLiteral("resendable"), true);     // ядро: запись в очереди есть
    QVERIFY(pushMessage(QStringLiteral("message_update"), refused));
    const MessageRow *row = c->messages()->find(QStringLiteral("F1"));
    QVERIFY(row->sendFailed());
    QCOMPARE(row->sendError, QStringLiteral("479"));
    QCOMPARE(c->menuActions(QStringLiteral("F1")),
             QStringList() << QStringLiteral("resend") << QStringLiteral("copy") << QStringLiteral("delete"));

    fake::answerInt("wa_resend", QString(), 0);
    c->resend(QStringLiteral("F1"));
    QTRY_COMPARE(fake::count("wa_resend"), 1);
    QCOMPARE(fake::lastCall("wa_resend"), chatJid() + QStringLiteral("\tF1"));
    // Ядро снова поставило в очередь: строка «ещё не ушло», «повторить» пропало.
    refused.insert(QStringLiteral("status"), 1);
    refused.remove(QStringLiteral("sendError"));
    refused.remove(QStringLiteral("resendable"));
    QVERIFY(pushMessage(QStringLiteral("message_update"), refused));
    QVERIFY(!c->menuActions(QStringLiteral("F1")).contains(QStringLiteral("resend")));
    c->resend(QStringLiteral("F1"));                 // не неудачное - ничего
    QTest::qWait(30);
    QCOMPARE(fake::count("wa_resend"), 1);

    // Ядро не взяло повтор (записи в очереди уже нет) - диалог по-русски.
    refused.insert(QStringLiteral("status"), 0);
    refused.insert(QStringLiteral("sendError"), QStringLiteral("479"));
    refused.insert(QStringLiteral("resendable"), true);
    QVERIFY(pushMessage(QStringLiteral("message_update"), refused));
    QSignalSpy failed(c, SIGNAL(failed(QString, QString)));
    fake::fail("wa_resend", QString(), QStringLiteral("nothing to send again: the message is not in the outbox"));
    c->resend(QStringLiteral("F1"));
    QTRY_COMPARE(failed.count(), 1);
    QCOMPARE(failed.at(0).at(0).toString(), QStringLiteral("Не отправилось"));
    QCOMPARE(failed.at(0).at(1).toString(), QStringLiteral("Это сообщение уже нельзя отправить снова."));
    const int resends = fake::count("wa_resend");

    // Ревью: ядро снова отправить не может - «повторить» не предлагается, и
    // в ядро ничего не идёт: файла нет («file»: resendable ядро не ставит)…
    refused.insert(QStringLiteral("sendError"), QStringLiteral("file"));
    refused.remove(QStringLiteral("resendable"));
    QVERIFY(pushMessage(QStringLiteral("message_update"), refused));
    QVERIFY(c->messages()->find(QStringLiteral("F1"))->sendFailed());
    QCOMPARE(c->menuActions(QStringLiteral("F1")), QStringList() << QStringLiteral("copy") << QStringLiteral("delete"));
    c->resend(QStringLiteral("F1"));
    // …и отказ, сохранённый прежней версией ядра (463 до очереди), - тоже.
    refused.insert(QStringLiteral("sendError"), QStringLiteral("463"));
    QVERIFY(pushMessage(QStringLiteral("message_update"), refused));
    QCOMPARE(c->menuActions(QStringLiteral("F1")), QStringList() << QStringLiteral("copy") << QStringLiteral("delete"));
    c->resend(QStringLiteral("F1"));
    QTest::qWait(30);
    QCOMPARE(fake::count("wa_resend"), resends);
    QCOMPARE(failed.count(), 1);
}

void TestChatSend::menuActionsByState()
{
    // Пункты меню сообщения решает чат (страница - только тексты).
    ChatSession *c = openChat();
    QVERIFY(addOwnText(c, QStringLiteral("O1"), QStringLiteral("своё")));
    QCOMPARE(c->menuActions(QStringLiteral("O1")),
             QStringList() << QStringLiteral("reply") << QStringLiteral("react") << QStringLiteral("copy")
                           << QStringLiteral("forward") << QStringLiteral("edit") << QStringLiteral("delete")
                           << QStringLiteral("revoke"));
    QJsonObject theirs = sentMessage(QStringLiteral("T1"), QStringLiteral("image"), QString());
    theirs.insert(QStringLiteral("fromMe"), false);
    theirs.insert(QStringLiteral("sender"), chatJid());
    theirs.insert(QStringLiteral("status"), 0);
    QVERIFY(pushMessage(QStringLiteral("message"), theirs));
    QCOMPARE(c->menuActions(QStringLiteral("T1")),
             QStringList() << QStringLiteral("reply") << QStringLiteral("react") << QStringLiteral("forward")
                           << QStringLiteral("delete"));
    QCOMPARE(c->menuActions(QStringLiteral("nope")), QStringList());
}

void TestChatSend::editAppliedBeforeStrip()
{
    // Sup ConversationPage: при правке «отправить» - это правка; выбранные
    // файлы ждут в полосе и уходят следующим «отправить» (раньше правка
    // уходила подписью к первому файлу и не применялась).
    ChatSession *c = openChat();
    QVERIFY(addOwnText(c, QStringLiteral("E1"), QStringLiteral("опечатка")));
    const QString a1 = c->addAttachment(QStringLiteral("IMG_1.jpg"), QStringLiteral("image/jpeg"), false);
    c->attachmentReady(a1, touch(QStringLiteral("cccccccccc01.jpg")), QString(), 0, 0, 0);
    c->startEdit(QStringLiteral("E1"));
    c->setDraft(QStringLiteral("без опечатки"));
    QVERIFY(c->canSend());
    fake::answerInt("wa_edit_message", QString(), 1);
    c->send();
    QTRY_COMPARE(fake::count("wa_edit_message"), 1);
    QCOMPARE(fake::lastRequest("wa_edit_message").value(QStringLiteral("text")).toString(), QStringLiteral("без опечатки"));
    QCOMPARE(fake::lastRequest("wa_edit_message").value(QStringLiteral("id")).toString(), QStringLiteral("E1"));
    QTest::qWait(30);
    QCOMPARE(fake::count("wa_send_media"), 0);
    QVERIFY(c->attachmentsShown());                 // файл - на месте
    QVERIFY(!c->replying());
    QCOMPARE(c->draft(), QString());
    QVERIFY(c->canSend());                          // полоса готова - отправить её
    c->setDraft(QStringLiteral("подпись"));
    c->send();
    QTRY_COMPARE(fake::count("wa_send_media"), 1);
    QCOMPARE(json::str(fake::lastRequest("wa_send_media"), "caption"), QStringLiteral("подпись"));
    QCOMPARE(fake::count("wa_edit_message"), 1);
    QVERIFY(!c->attachmentsShown());
}

void TestChatSend::editFailsBackAsEdit()
{
    // Правка не ушла (страница на месте): в строку ввода - снова правкой того
    // же сообщения, а не новым текстом.
    ChatSession *c = openChat();
    QVERIFY(addOwnText(c, QStringLiteral("E2"), QStringLiteral("было")));
    QSignalSpy failed(c, SIGNAL(failed(QString, QString)));
    c->startEdit(QStringLiteral("E2"));
    c->setDraft(QStringLiteral("стало"));
    fake::fail("wa_edit_message", QString(), QStringLiteral("not connected"));
    c->send();
    QTRY_COMPARE(failed.count(), 1);
    QCOMPARE(failed.at(0).at(1).toString(), QStringLiteral("Нет соединения с WhatsApp."));
    QVERIFY(c->replying());
    QCOMPARE(c->replyTitle(), QStringLiteral("Изменение сообщения"));
    QCOMPARE(c->draft(), QStringLiteral("стало"));
    fake::answerInt("wa_edit_message", QString(), 1);
    c->send();
    QTRY_COMPARE(fake::count("wa_edit_message"), 2);
    QCOMPARE(fake::count("wa_send_text"), 0);
}

void TestChatSend::editDoesNotHoldComposer()
{
    // Правка уходит на сервер в самом вызове (секунды на плохой связи):
    // строка ввода её не ждёт - следующий текст уходит сразу.
    ChatSession *c = openChat();
    QVERIFY(addOwnText(c, QStringLiteral("E3"), QStringLiteral("раз")));
    c->startEdit(QStringLiteral("E3"));
    c->setDraft(QStringLiteral("два"));
    ::fake_hold("wa_edit_message", 1);
    c->send();
    QTRY_COMPARE(::fake_held_calls("wa_edit_message"), 1);
    c->setDraft(QStringLiteral("и ещё"));
    QVERIFY(c->canSend());
    c->send();
    QTRY_COMPARE(fake::count("wa_send_text"), 1);
    QCOMPARE(::fake_held_calls("wa_edit_message"), 1);
    ::fake_hold("wa_edit_message", 0);
    QTRY_COMPARE(fake::count("wa_edit_message"), 1);
}

void TestChatSend::batchOrderWithVoiceBetween()
{
    // Файлы полосы - по порядку и по одному; голосовое, отправленное, пока
    // первый ещё в ядре, встаёт за ними и порядок не трогает (раньше его
    // ответ двигал полосу: два файла шли разом и могли переставиться).
    ChatSession *c = openChat();
    QStringList paths;
    for (int i = 1; i <= 3; ++i) {
        const QString key = c->addAttachment(QStringLiteral("IMG_%1.jpg").arg(i), QStringLiteral("image/jpeg"), false);
        paths << touch(QStringLiteral("dddddddddd0%1.jpg").arg(i));
        c->attachmentReady(key, paths.last(), QString(), 0, 0, 0);
    }
    ::fake_hold("wa_send_media", 1);
    c->send();
    QTRY_COMPARE(::fake_held_calls("wa_send_media"), 1);
    const QString m4a = touch(QStringLiteral("eeeeeeeeee01.m4a"));
    OutgoingMedia voice = c->beginVoice(2000);
    voice.path = m4a;
    voice.wav = false;
    c->sendMedia(voice);
    QTest::qWait(50);
    QCOMPARE(::fake_held_calls("wa_send_media"), 1);       // всё ещё по одному
    ::fake_hold("wa_send_media", 0);
    QTRY_COMPARE(fake::count("wa_send_media"), 4);
    QTRY_VERIFY(!c->loading());
    const QStringList calls = fake::calls("wa_send_media");
    for (int i = 0; i < 3; ++i)
        QCOMPARE(json::str(QJsonDocument::fromJson(calls.at(i).toUtf8()).object(), "path"), paths.at(i));
    QCOMPARE(json::str(QJsonDocument::fromJson(calls.at(3).toUtf8()).object(), "kind"), QStringLiteral("ptt"));
}

void TestChatSend::textFailureKeepsNewDraft()
{
    // Строка ввода свободна сразу после «отправить»: ядро не взяло текст, а
    // человек уже пишет следующее - не затираем (неудача - диалогом).
    ChatSession *c = openChat();
    QSignalSpy failed(c, SIGNAL(failed(QString, QString)));
    fake::fail("wa_send_text", QString(), QStringLiteral("not logged in"));
    ::fake_hold("wa_send_text", 1);
    c->setDraft(QStringLiteral("первое"));
    c->send();
    QTRY_COMPARE(::fake_held_calls("wa_send_text"), 1);
    c->setDraft(QStringLiteral("второе"));
    ::fake_hold("wa_send_text", 0);
    QTRY_COMPARE(failed.count(), 1);
    QCOMPARE(failed.at(0).at(1).toString(), QStringLiteral("not logged in"));
    QCOMPARE(c->draft(), QStringLiteral("второе"));
    // Свободна - текст (и ответ, на который он был) возвращаются.
    QVERIFY(addOwnText(c, QStringLiteral("Q9"), QStringLiteral("вопрос")));
    c->setDraft(QString());
    c->startReply(QStringLiteral("Q9"));
    c->setDraft(QStringLiteral("ответ"));
    c->send();
    QVERIFY(!c->replying());
    QTRY_COMPARE(failed.count(), 2);
    QCOMPARE(c->draft(), QStringLiteral("ответ"));
    QVERIFY(c->replying());
    QCOMPARE(json::str(fake::lastRequest("wa_send_text"), "quotedId"), QStringLiteral("Q9"));
}

QTEST_GUILESS_MAIN(TestChatSend)
#include "tst_chatsend.moc"

// ===================================================== ui2

namespace {

QJsonObject stickerRow(const QString &path, bool favorite)
{
    QJsonObject o;
    o.insert(QStringLiteral("path"), path);
    o.insert(QStringLiteral("width"), 512);
    o.insert(QStringLiteral("height"), 512);
    o.insert(QStringLiteral("animated"), false);
    if (favorite) {
        o.insert(QStringLiteral("favorite"), true);
        o.insert(QStringLiteral("key"), QStringLiteral("AAA"));
    } else {
        o.insert(QStringLiteral("chat"), QLatin1String(kChat));
        o.insert(QStringLiteral("id"), QStringLiteral("ST1"));
    }
    return o;
}

} // namespace

void TestChatSend::stickerPanelLoads()
{
    ChatSession *c = openChat();
    QVERIFY(!c->stickerTab());
    QCOMPARE(c->emojiTabOpacity(), 1.0);
    QCOMPARE(c->stickerTabOpacity(), 0.5);
    QTest::qWait(50);
    QCOMPARE(fake::count("wa_get_stickers"), 0);     // вкладку не открывали - не читаем

    // Избранные с телефона, потом увиденные в чатах - как отдало ядро.
    QJsonArray rows;
    rows << stickerRow(QStringLiteral("C:\\wa\\stickers\\fav-AAA.webp"), true)
         << stickerRow(QStringLiteral("C:\\wa\\media\\chat\\ST1.webp"), false);
    fake::answer("wa_get_stickers", QString(), rows);
    QSignalSpy tab(c, SIGNAL(stickerTabChanged()));
    c->setStickerTab(true);
    QCOMPARE(tab.count(), 1);
    QVERIFY(c->stickerTab());
    QCOMPARE(c->stickerTabOpacity(), 1.0);
    QCOMPARE(c->emojiTabOpacity(), 0.5);
    QTRY_COMPARE(c->stickers()->count(), 2);
    QCOMPARE(fake::lastCall("wa_get_stickers"), QStringLiteral("{\"limit\":60}"));
    QVERIFY(c->stickers()->at(0).favorite);
    QCOMPARE(c->stickers()->pathAt(1), QStringLiteral("C:\\wa\\media\\chat\\ST1.webp"));
    QCOMPARE(c->stickers()->pathAt(7), QString());
    QVERIFY(!c->stickersHint());
    StickerModel *m = c->stickers();
    QCOMPARE(m->data(m->index(0), StickerModel::PathRole).toString(),
             QStringLiteral("C:\\wa\\stickers\\fav-AAA.webp"));

    // Избранное на телефоне сменилось - перечитать (пока вкладка открыта).
    QJsonObject e = testutil::event(QStringLiteral("stickers"));
    fake::push(e);
    QTRY_COMPARE(fake::count("wa_get_stickers"), 2);
    // Панель снова показана - тоже (могли прийти новые в чатах).
    c->stickerPanelShown();
    QTRY_COMPARE(fake::count("wa_get_stickers"), 3);
    // Вкладка смайлов - события стикеров не читают ничего.
    c->setStickerTab(false);
    c->stickerPanelShown();
    fake::push(e);
    QTest::qWait(150);
    QCOMPARE(fake::count("wa_get_stickers"), 3);

    // Пусто - подсказка.
    fake::answer("wa_get_stickers", QString(), QJsonArray());
    c->setStickerTab(true);
    QTRY_VERIFY(c->stickersHint());
    QCOMPARE(c->stickers()->count(), 0);
}

void TestChatSend::stickerRequest()
{
    ChatSession *c = openChat();
    QVERIFY(addOwnText(c, QStringLiteral("Q1"), QStringLiteral("вопрос")));
    c->startReply(QStringLiteral("Q1"));
    QVERIFY(c->replying());
    QJsonObject pending = sentMessage(QStringLiteral("S1"), QStringLiteral("sticker"), QString());
    pending.insert(QStringLiteral("ts"), double(QDateTime::currentMSecsSinceEpoch() / 1000 + 5));
    QJsonObject media;
    media.insert(QStringLiteral("path"), QStringLiteral("C:\\wa\\media\\chat\\S1.webp"));
    media.insert(QStringLiteral("mime"), QStringLiteral("image/webp"));
    pending.insert(QStringLiteral("media"), media);
    fake::answer("wa_send_sticker", QString(), pending);
    QJsonArray rows;
    rows << stickerRow(QStringLiteral("C:\\wa\\stickers\\fav-AAA.webp"), true);
    fake::answer("wa_get_stickers", QString(), rows);
    c->setStickerTab(true);
    QTRY_COMPARE(c->stickers()->count(), 1);

    c->sendStickerAt(0);
    QVERIFY(!c->replying());        // цитата ушла со стикером
    QTRY_COMPARE(fake::count("wa_send_sticker"), 1);
    const QJsonObject q = fake::lastRequest("wa_send_sticker");
    QCOMPARE(json::str(q, "chat"), chatJid());
    QCOMPARE(json::str(q, "path"), QStringLiteral("C:\\wa\\stickers\\fav-AAA.webp"));
    QCOMPARE(json::str(q, "quotedId"), QStringLiteral("Q1"));
    // Строка «ещё не ушло» - сразу, с часами.
    QTRY_VERIFY(c->messages()->find(QStringLiteral("S1")) != nullptr);
    MessageModel *m = c->messages();
    const int row = m->indexOf(QStringLiteral("S1"));
    QCOMPARE(m->data(m->index(row), MessageModel::TicksRole).toString(), QString(QChar(0x25F7)));

    // Без ответа - quotedId пуст; путь строки - и пустой путь никуда не уходит.
    c->sendSticker(QStringLiteral("C:\\wa\\stickers\\fav-BBB.webp"));
    QTRY_COMPARE(fake::count("wa_send_sticker"), 2);
    QCOMPARE(json::str(fake::lastRequest("wa_send_sticker"), "quotedId"), QString());
    c->sendSticker(QString());
    c->sendStickerAt(9);
    QTest::qWait(50);
    QCOMPARE(fake::count("wa_send_sticker"), 2);
}

void TestChatSend::stickerRefused()
{
    // Ядро не взяло (не WebP, файла нет): диалог, цитата - обратно.
    ChatSession *c = openChat();
    QVERIFY(addOwnText(c, QStringLiteral("Q1"), QStringLiteral("вопрос")));
    c->startReply(QStringLiteral("Q1"));
    QSignalSpy failed(c, SIGNAL(failed(QString,QString)));
    fake::fail("wa_send_sticker", QString(), QStringLiteral("not a WebP sticker"));
    c->sendSticker(QStringLiteral("C:\\wa\\x.was"));
    QTRY_COMPARE(failed.count(), 1);
    QCOMPARE(failed.at(0).at(0).toString(), QStringLiteral("Стикер не отправился"));
    QVERIFY(c->replying());
    // Чат только для админов - не отправляет вовсе.
    QJsonObject chat = testutil::Chat(chatJid(), QStringLiteral("Анна"), 1727280000).readOnly().json();
    QSignalSpy readOnly(c, SIGNAL(readOnlyChanged()));
    fake::push(testutil::chatEvent(chat));
    QTRY_COMPARE(readOnly.count(), 1);
    const int sent = fake::count("wa_send_sticker");
    c->sendSticker(QStringLiteral("C:\\wa\\stickers\\fav-AAA.webp"));
    QTest::qWait(50);
    QCOMPARE(fake::count("wa_send_sticker"), sent);
}

void TestChatSend::downloadProgressAndCancel()
{
    // Документ качается по нажатию: события progress - полоса в пузыре (роль
    // progress), «✕» - wa_cancel_transfer; ядро обрывает загрузку ошибкой
    // 499 - это не неудача: без диалога, в пузыре «повторить».
    ChatSession *c = openChat();
    QJsonObject doc;
    doc.insert(QStringLiteral("chat"), chatJid());
    doc.insert(QStringLiteral("id"), QStringLiteral("D1"));
    doc.insert(QStringLiteral("ts"), 1727280000.0);
    doc.insert(QStringLiteral("kind"), QStringLiteral("document"));
    QJsonObject media;
    media.insert(QStringLiteral("mime"), QStringLiteral("application/pdf"));
    media.insert(QStringLiteral("size"), 1000);
    media.insert(QStringLiteral("fileName"), QStringLiteral("a.pdf"));
    doc.insert(QStringLiteral("media"), media);
    QVERIFY(pushMessage(QStringLiteral("message"), doc));
    QTRY_VERIFY(c->messages()->find(QStringLiteral("D1")) != nullptr);
    MessageModel *m = c->messages();
    QSignalSpy failed(c, SIGNAL(failed(QString,QString)));

    ::fake_hold("wa_download_media", 1);
    c->openMedia(QStringLiteral("D1"));
    QTRY_COMPARE(::fake_held_calls("wa_download_media"), 1);
    QVERIFY(m->find(QStringLiteral("D1"))->busy);

    auto progress = [this](const QString &chat, const QString &id, double done, double total) {
        QJsonObject e = testutil::event(QStringLiteral("progress"));
        e.insert(QStringLiteral("chat"), chat);
        e.insert(QStringLiteral("id"), id);
        e.insert(QStringLiteral("done"), done);
        e.insert(QStringLiteral("total"), total);
        QSignalSpy batch(session_->client(), SIGNAL(batchDone()));
        fake::push(e);
        QTRY_VERIFY(batch.count() >= 1);
    };
    progress(chatJid(), QStringLiteral("D1"), 500, 1000);
    const int row = m->indexOf(QStringLiteral("D1"));
    QCOMPARE(m->data(m->index(row), MessageModel::ProgressRole).toDouble(), 0.5);
    // Другой чат с тем же id - мимо.
    progress(QStringLiteral("79009999999@s.whatsapp.net"), QStringLiteral("D1"), 900, 1000);
    QCOMPARE(m->data(m->index(row), MessageModel::ProgressRole).toDouble(), 0.5);

    fake::answerInt("wa_cancel_transfer", QString(), 1);
    c->cancelTransfer(QStringLiteral("D1"));
    QTRY_COMPARE(fake::count("wa_cancel_transfer"), 1);
    QCOMPARE(fake::lastCall("wa_cancel_transfer"), chatJid() + QStringLiteral("\tD1"));
    // Ядро: остановилась (done -1), загрузка - ошибкой 499.
    progress(chatJid(), QStringLiteral("D1"), -1, 1000);
    QCOMPARE(m->data(m->index(row), MessageModel::ProgressRole).toDouble(), -1.0);
    fake::fail("wa_download_media", QString(), QStringLiteral("download cancelled (499)"));
    ::fake_hold("wa_download_media", 0);
    QTRY_VERIFY(!m->find(QStringLiteral("D1"))->busy);
    QTRY_VERIFY(m->find(QStringLiteral("D1"))->failed);
    QTest::qWait(50);
    QCOMPARE(failed.count(), 0);

    // Нечего было останавливать - ничего и не меняется (а неудача потом -
    // снова диалогом: пометка «остановлено» снята).
    fake::answerInt("wa_cancel_transfer", QString(), 0);
    ::fake_hold("wa_download_media", 1);
    c->openMedia(QStringLiteral("D1"));
    QTRY_COMPARE(::fake_held_calls("wa_download_media"), 1);
    progress(chatJid(), QStringLiteral("D1"), 100, 1000);
    c->cancelTransfer(QStringLiteral("D1"));
    QTRY_COMPARE(fake::count("wa_cancel_transfer"), 2);
    QTest::qWait(50);
    fake::fail("wa_download_media", QString(), QStringLiteral("connection reset"));
    ::fake_hold("wa_download_media", 0);
    QTRY_COMPARE(failed.count(), 1);
    QCOMPARE(failed.at(0).at(0).toString(), QStringLiteral("Документ не открыть"));

    // Без передачи «✕» не зовёт ядро.
    progress(chatJid(), QStringLiteral("D1"), 1000, 1000);
    c->cancelTransfer(QStringLiteral("D1"));
    QTest::qWait(50);
    QCOMPARE(fake::count("wa_cancel_transfer"), 2);
}

void TestChatSend::uploadCancelled()
{
    // Своё вложение выгружается: полоса; «✕» - ядро отменяет (status 0,
    // sendError cancelled): «отправка отменена» и «повторить отправку».
    ChatSession *c = openChat();
    QJsonObject own = sentMessage(QStringLiteral("U1"), QStringLiteral("image"), QString());
    own.insert(QStringLiteral("ts"), double(QDateTime::currentMSecsSinceEpoch() / 1000));
    QJsonObject media;
    media.insert(QStringLiteral("path"), QStringLiteral("C:\\wa\\outbox\\0123456789ab.jpg"));
    media.insert(QStringLiteral("size"), 4000000);
    own.insert(QStringLiteral("media"), media);
    QVERIFY(pushMessage(QStringLiteral("message"), own));
    QTRY_VERIFY(c->messages()->find(QStringLiteral("U1")) != nullptr);
    MessageModel *m = c->messages();
    QJsonObject e = testutil::event(QStringLiteral("progress"));
    e.insert(QStringLiteral("chat"), chatJid());
    e.insert(QStringLiteral("id"), QStringLiteral("U1"));
    e.insert(QStringLiteral("done"), 1000000.0);
    e.insert(QStringLiteral("total"), 4000000.0);
    QSignalSpy batch(session_->client(), SIGNAL(batchDone()));
    fake::push(e);
    QTRY_VERIFY(batch.count() >= 1);
    QCOMPARE(m->data(m->index(m->indexOf(QStringLiteral("U1"))), MessageModel::ProgressRole).toDouble(), 0.25);

    QSignalSpy failed(c, SIGNAL(failed(QString,QString)));
    fake::answerInt("wa_cancel_transfer", QString(), 1);
    c->cancelTransfer(QStringLiteral("U1"));
    QTRY_COMPARE(fake::count("wa_cancel_transfer"), 1);
    QJsonObject cancelled = own;
    cancelled.insert(QStringLiteral("status"), 0);
    cancelled.insert(QStringLiteral("sendError"), QStringLiteral("cancelled"));
    cancelled.insert(QStringLiteral("resendable"), true);
    QVERIFY(pushMessage(QStringLiteral("message_update"), cancelled));
    const MessageRow *row = m->find(QStringLiteral("U1"));
    QVERIFY(row->sendFailed());
    QVERIFY(!row->transferring());      // выгрузка кончилась - полосы нет
    QCOMPARE(text::sendFailedText(row->sendError), QStringLiteral("отправка отменена"));
    QCOMPARE(c->menuActions(QStringLiteral("U1")).value(0), QStringLiteral("resend"));
    QTest::qWait(50);
    QCOMPARE(failed.count(), 0);
}

// ===================================================== ревью ui2

void TestChatSend::stickerHintGoesWhenFilled()
{
    // Подсказка «пусто» лежит поверх сетки: список из пустого стал непустым
    // (избранное на телефоне докачалось, в чате пришёл стикер) - подсказка
    // уходит (stickersStateChanged), а не висит над стикерами.
    ChatSession *c = openChat();
    fake::answer("wa_get_stickers", QString(), QJsonArray());
    QSignalSpy state(c, SIGNAL(stickersStateChanged()));
    c->setStickerTab(true);
    QTRY_VERIFY(c->stickersHint());
    const int empty = state.count();

    QJsonArray rows;
    rows << stickerRow(QStringLiteral("C:\\wa\\stickers\\fav-AAA.webp"), true);
    fake::answer("wa_get_stickers", QString(), rows);
    QVERIFY(pushEvent(testutil::event(QStringLiteral("stickers"))));
    QTRY_COMPARE(c->stickers()->count(), 1);
    QVERIFY(!c->stickersHint());
    QCOMPARE(state.count(), empty + 1);

    // Непустой снова непустой - подсказка не менялась, сигнала нет.
    c->stickerPanelShown();
    QTRY_COMPARE(fake::count("wa_get_stickers"), 3);
    QTest::qWait(50);
    QCOMPARE(state.count(), empty + 1);
    // Опустел - подсказка снова.
    fake::answer("wa_get_stickers", QString(), QJsonArray());
    c->stickerPanelShown();
    QTRY_VERIFY(c->stickersHint());
    QCOMPARE(state.count(), empty + 2);
}

void TestChatSend::stickerPanelPointerOnly()
{
    // Открытая панель стикеров держит фокус клавиатуры (так прячется
    // экранная), и ItemClick сетки отправлял стикер по Enter или пробелу. У
    // сетки ItemClick нет: стикер уходит только Tapped плитки, а Tapped с
    // клавиатуры не приходит. XAML здесь не запустить - проверяется разметка.
    QFile file(QString::fromUtf8(WA_SRC_DIR) + QStringLiteral("/app/pages/ChatPage.xaml"));
    QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(file.fileName()));
    QXmlStreamReader xml(&file);
    int depth = 0;
    int panelDepth = -1;        // -1 - ещё не нашли, -2 - уже прошли
    bool found = false;
    QString clickEnabled;
    QString itemClick;
    QStringList tapped;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement()) {
            ++depth;
            const QXmlStreamAttributes a = xml.attributes();
            if (panelDepth == -1 && xml.name() == QLatin1String("GridView")) {
                for (int i = 0; i < a.size(); ++i) {
                    if (a.at(i).qualifiedName() == QLatin1String("x:Name")
                        && a.at(i).value() == QLatin1String("StickerPanel"))
                        found = true;
                }
                if (found) {
                    panelDepth = depth;
                    clickEnabled = a.value(QLatin1String("IsItemClickEnabled")).toString();
                    itemClick = a.value(QLatin1String("ItemClick")).toString();
                }
            } else if (panelDepth > 0 && a.hasAttribute(QLatin1String("Tapped"))) {
                tapped << a.value(QLatin1String("Tapped")).toString();
            }
        } else if (xml.isEndElement()) {
            if (depth == panelDepth)
                panelDepth = -2;
            --depth;
        }
    }
    QVERIFY2(!xml.hasError(), qPrintable(xml.errorString()));
    QVERIFY(found);
    QCOMPARE(clickEnabled, QStringLiteral("False"));
    QCOMPARE(itemClick, QString());
    QCOMPARE(tapped, QStringList() << QStringLiteral("OnStickerTapped"));
}

void TestChatSend::voiceDownloadCancelled()
{
    // Голосовое для проигрывателя качает prepareVoice (wa_voice_wav), у
    // пузыря - те же полоса и «✕». Остановленное - не неудача: без диалога
    // «Не воспроизвести»; и пометка «остановлено» не остаётся - настоящая
    // неудача потом снова диалогом.
    ChatSession *c = openChat();
    QJsonObject voice;
    voice.insert(QStringLiteral("chat"), chatJid());
    voice.insert(QStringLiteral("id"), QStringLiteral("V1"));
    voice.insert(QStringLiteral("ts"), 1727280000.0);
    voice.insert(QStringLiteral("kind"), QStringLiteral("ptt"));
    QJsonObject media;
    media.insert(QStringLiteral("mime"), QStringLiteral("audio/ogg; codecs=opus"));
    media.insert(QStringLiteral("size"), 50000);
    voice.insert(QStringLiteral("media"), media);
    QVERIFY(pushMessage(QStringLiteral("message"), voice));
    QTRY_VERIFY(c->messages()->find(QStringLiteral("V1")) != nullptr);
    MessageModel *m = c->messages();
    QSignalSpy failed(c, SIGNAL(failed(QString,QString)));
    QSignalSpy ready(c, SIGNAL(voiceReady(QString,QString,QString)));

    ::fake_hold("wa_voice_wav", 1);
    c->prepareVoice(QStringLiteral("V1"));
    QTRY_COMPARE(::fake_held_calls("wa_voice_wav"), 1);
    QVERIFY(pushProgress(QStringLiteral("V1"), 500, 1000));
    QCOMPARE(m->data(m->index(m->indexOf(QStringLiteral("V1"))), MessageModel::ProgressRole).toDouble(), 0.5);
    fake::answerInt("wa_cancel_transfer", QString(), 1);
    c->cancelTransfer(QStringLiteral("V1"));
    QTRY_COMPARE(fake::count("wa_cancel_transfer"), 1);
    QCOMPARE(fake::lastCall("wa_cancel_transfer"), chatJid() + QStringLiteral("\tV1"));
    QTest::qWait(50);       // ответ «остановлена» - пока голосовое ещё качается
    fake::fail("wa_voice_wav", QString(), QStringLiteral("download cancelled (499)"));
    ::fake_hold("wa_voice_wav", 0);
    QTRY_VERIFY(!m->find(QStringLiteral("V1"))->busy);
    QTest::qWait(50);
    QCOMPARE(failed.count(), 0);
    QCOMPARE(ready.count(), 0);
    QCOMPARE(c->voiceWanted(), QString());

    // Настоящая неудача потом - снова диалогом.
    fake::fail("wa_voice_wav", QString(), QStringLiteral("connection reset"));
    c->prepareVoice(QStringLiteral("V1"));
    QTRY_COMPARE(failed.count(), 1);
    QCOMPARE(failed.at(0).at(0).toString(), QStringLiteral("Не воспроизвести"));
}

void TestChatSend::albumCancelStopsQueued()
{
    // Альбом из четырёх фото качается сам: очередь само качающегося - два
    // потока, два фото идут, два ждут. «✕» первого пузыря останавливает все:
    // идущие - ядро (обрыв 499 без диалога), ждущие ядро не знает - они
    // отзываются здесь (в ядро не идут) и сразу ждут «повторить». Ни одно не
    // помечено «не скачалось» до перезапуска.
    ChatSession *c = openChat();
    QVERIFY(pushEvent(testutil::stateEvent(QStringLiteral("open"), 0, QString())));
    QVERIFY(session_->client()->isOpen());
    const qint64 ts = QDateTime::currentMSecsSinceEpoch() / 1000;
    QStringList ids;
    for (int i = 1; i <= 4; ++i) {
        const QString id = QStringLiteral("P") + QString::number(i);
        QJsonObject p;
        p.insert(QStringLiteral("chat"), chatJid());
        p.insert(QStringLiteral("id"), id);
        p.insert(QStringLiteral("ts"), double(ts + i));
        p.insert(QStringLiteral("kind"), QStringLiteral("image"));
        p.insert(QStringLiteral("album"), QStringLiteral("ALB"));
        QJsonObject media;
        media.insert(QStringLiteral("mime"), QStringLiteral("image/jpeg"));
        media.insert(QStringLiteral("size"), 120000);
        p.insert(QStringLiteral("media"), media);
        QVERIFY(pushMessage(QStringLiteral("message"), p));
        ids << id;
    }
    MessageModel *m = c->messages();
    QTRY_VERIFY(m->find(QStringLiteral("P4")) != nullptr);
    QVERIFY(m->find(QStringLiteral("P1"))->albumLead());
    QCOMPARE(m->find(QStringLiteral("P1"))->albumIds, ids);

    ::fake_hold("wa_download_media", 1);
    for (int i = 0; i < ids.size(); ++i)
        c->wantMedia(ids.at(i));
    QTRY_COMPARE(::fake_held_calls("wa_download_media"), 2);
    for (int i = 0; i < ids.size(); ++i)
        QVERIFY(m->find(ids.at(i))->busy);
    QVERIFY(pushProgress(QStringLiteral("P1"), 30000, 120000));

    QSignalSpy failed(c, SIGNAL(failed(QString,QString)));
    fake::answerInt("wa_cancel_transfer", QString(), 1);
    c->cancelTransfer(QStringLiteral("P1"));
    // Ждущие отозваны сразу: не заняты, в пузыре «повторить».
    QVERIFY(!m->find(QStringLiteral("P3"))->busy);
    QVERIFY(m->find(QStringLiteral("P3"))->failed);
    QVERIFY(!m->find(QStringLiteral("P4"))->busy);
    QVERIFY(m->find(QStringLiteral("P4"))->failed);
    // Идущие - ядру.
    QTRY_COMPARE(fake::count("wa_cancel_transfer"), 2);
    QStringList stopped = fake::calls("wa_cancel_transfer");
    stopped.sort();
    QCOMPARE(stopped, QStringList() << chatJid() + QStringLiteral("\tP1") << chatJid() + QStringLiteral("\tP2"));
    QTest::qWait(50);
    fake::fail("wa_download_media", QString(), QStringLiteral("download cancelled (499)"));
    ::fake_hold("wa_download_media", 0);
    QTRY_VERIFY(!m->find(QStringLiteral("P1"))->busy && !m->find(QStringLiteral("P2"))->busy);
    QVERIFY(m->find(QStringLiteral("P1"))->failed);
    QVERIFY(m->find(QStringLiteral("P2"))->failed);
    QTest::qWait(150);
    QCOMPARE(fake::count("wa_download_media"), 2);      // отозванные в ядро не пошли
    QCOMPARE(failed.count(), 0);
    for (int i = 0; i < ids.size(); ++i)
        QVERIFY(!session_->photoFailed(chatJid(), ids.at(i)));
}
