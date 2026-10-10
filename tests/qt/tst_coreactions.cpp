// core/wa/waclient: обёртки этапа «действия» (очередь отправки, передачи,
// профиль, стикеры) против поддельного ядра.
//
// Что проверяется: JSON и аргументы, которые уходят в ядро (docs/core-api.md,
// «Действия»), ответы - на поток окна, новые события в сигналы (progress,
// stickers, online у presence - presenceChanged при этом как прежде), и
// очереди: само качающееся фото идёт в ядро с WA_DL_NO_REUPLOAD (стикер - без
// него: его нажатием не скачать), свой профиль не
// держит короткие действия, сохранённая аватарка не ждёт сетевых аватарок.
// Ревью ui2: «✕» (wa_cancel_transfer) - своя очередь, не ждёт запросов к
// серверу в очереди действий; само качающееся, ещё ждущее очереди,
// отзывается (withdrawJob) - в ядро не идёт и ответа нет, начатое - нет.

#include <QtTest/QtTest>

#include "json/jsonread.h"
#include "log/log.h"
#include "support/fake.h"
#include "support/testutil.h"
#include "wa/coreapi.h"
#include "wa/waclient.h"

using namespace wa;

class TestCoreActions : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();
    void requests();
    void failures();
    void prefetchNeverAsksThePhone();
    void events();
    void profileDoesNotHoldActions();
    void cachedPictureDoesNotWaitForTheNetwork();
    void cancelDoesNotWaitForActions();
    void withdrawnPrefetchNeverRuns();

private:
    QTemporaryDir dir_;
};

namespace {

WaClient *startClient(QObject *parent, const QString &dir)
{
    WaClient *c = new WaClient(parent);
    const bool ok = c->start(dir, WaClient::options(QStringLiteral("Windows"), false, true, true));
    return ok ? c : nullptr;
}

// Ответ одного вызова - на поток окна.
struct Answer {
    bool done;
    Reply reply;
    Answer() : done(false) {}
    ReplyHandler handler()
    {
        Answer *self = this;
        return [self](const Reply &r) { self->reply = r; self->done = true; };
    }
};

const char *const kChat = "79001111111@s.whatsapp.net";

QString chat()
{
    return QString::fromLatin1(kChat);
}

} // namespace

void TestCoreActions::initTestCase()
{
    QVERIFY(dir_.isValid());
    QString error;
    QVERIFY2(loadCore(&error), qPrintable(error));
    Log::open(dir_.path(), QStringLiteral("0.0.0.1"));
}

void TestCoreActions::init()
{
    fake::reset();
}

void TestCoreActions::requests()
{
    QScopedPointer<WaClient> c(startClient(nullptr, dir_.path()));
    QVERIFY(c);

    Answer resend;
    c->resend(chat(), QStringLiteral("OUT1"), c.data(), resend.handler());
    QTRY_VERIFY(resend.done);
    QVERIFY(resend.reply.ok);
    QCOMPARE(fake::lastCall("wa_resend"), chat() + QStringLiteral("\tOUT1"));

    fake::answerInt("wa_cancel_transfer", QStringLiteral("DOC1"), 1);
    Answer cancel;
    c->cancelTransfer(chat(), QStringLiteral("DOC1"), c.data(), cancel.handler());
    QTRY_VERIFY(cancel.done);
    QVERIFY(cancel.reply.ok);
    QCOMPARE(cancel.reply.value, 1);
    QCOMPARE(fake::lastCall("wa_cancel_transfer"), chat() + QStringLiteral("\tDOC1"));

    fake::answer("wa_send_sticker", QString(), QByteArray("{\"id\":\"S1\",\"status\":1,\"kind\":\"sticker\"}"));
    Answer sticker;
    c->sendSticker(chat(), QStringLiteral("C:\\wa\\stickers\\fav-AAA.webp"), QStringLiteral("Q1"), c.data(),
                   sticker.handler());
    QTRY_VERIFY(sticker.done);
    QCOMPARE(json::str(sticker.reply.object(), "id"), QStringLiteral("S1"));
    const QJsonObject s = fake::lastRequest("wa_send_sticker");
    QCOMPARE(json::str(s, "chat"), chat());
    QCOMPARE(json::str(s, "path"), QStringLiteral("C:\\wa\\stickers\\fav-AAA.webp"));
    QCOMPARE(json::str(s, "quotedId"), QStringLiteral("Q1"));

    fake::answer("wa_get_stickers", QString(),
                 QByteArray("[{\"path\":\"C:\\\\wa\\\\stickers\\\\fav-AAA.webp\",\"favorite\":true,\"key\":\"AAA\"}]"));
    Answer stickers;
    c->getStickers(60, c.data(), stickers.handler());
    QTRY_VERIFY(stickers.done);
    QCOMPARE(stickers.reply.array().size(), 1);
    QCOMPARE(fake::lastCall("wa_get_stickers"), QStringLiteral("{\"limit\":60}"));

    fake::answer("wa_get_about", chat(), QByteArray("{\"about\":\"Busy\",\"setAt\":1700000123}"));
    Answer about;
    c->getAbout(chat(), c.data(), about.handler());
    QTRY_VERIFY(about.done);
    QCOMPARE(json::str(about.reply.object(), "about"), QStringLiteral("Busy"));
    QCOMPARE(json::num(about.reply.object(), "setAt"), qint64(1700000123));

    QJsonObject name;
    name.insert(QStringLiteral("name"), QStringLiteral("Иван"));
    Answer profile;
    c->updateProfile(name, c.data(), profile.handler());
    QTRY_VERIFY(profile.done);
    QVERIFY(profile.reply.ok);
    QCOMPARE(json::str(fake::lastRequest("wa_update_profile"), "name"), QStringLiteral("Иван"));
    QJsonObject remove;
    remove.insert(QStringLiteral("removePhoto"), true);
    Answer removed;
    c->updateProfile(remove, c.data(), removed.handler());
    QTRY_VERIFY(removed.done);
    QCOMPARE(fake::lastCall("wa_update_profile"), QStringLiteral("{\"removePhoto\":true}"));

    fake::answer("wa_profile_picture_ex", QString(), QByteArray("C:\\wa\\avatars\\a.jpg"));
    Answer cached;
    c->cachedProfilePicture(chat(), false, c.data(), cached.handler());
    QTRY_VERIFY(cached.done);
    QCOMPARE(cached.reply.text(), QStringLiteral("C:\\wa\\avatars\\a.jpg"));
    QCOMPARE(fake::lastCall("wa_profile_picture_ex"), chat() + QStringLiteral("\t2"));      // WA_PIC_CACHED
    Answer cachedFull;
    c->cachedProfilePicture(chat(), true, c.data(), cachedFull.handler());
    QTRY_VERIFY(cachedFull.done);
    QCOMPARE(fake::lastCall("wa_profile_picture_ex"), chat() + QStringLiteral("\t3"));      // | WA_PIC_FULL
    QCOMPARE(fake::count("wa_profile_picture"), 0);
}

void TestCoreActions::failures()
{
    QScopedPointer<WaClient> c(startClient(nullptr, dir_.path()));
    QVERIFY(c);
    fake::fail("wa_resend", QString(), QStringLiteral("not a failed message of ours"));
    Answer resend;
    c->resend(chat(), QStringLiteral("OUT2"), c.data(), resend.handler());
    QTRY_VERIFY(resend.done);
    QVERIFY(!resend.reply.ok);
    QCOMPARE(resend.reply.error, QStringLiteral("not a failed message of ours"));

    fake::fail("wa_get_about", QString(), QStringLiteral("not connected"));
    Answer about;
    c->getAbout(chat(), c.data(), about.handler());
    QTRY_VERIFY(about.done);
    QVERIFY(about.reply.notConnected());

    fake::fail("wa_send_sticker", QString(), QStringLiteral("cannot send: not a WebP sticker"));
    Answer sticker;
    c->sendSticker(chat(), QStringLiteral("C:\\x.was"), QString(), c.data(), sticker.handler());
    QTRY_VERIFY(sticker.done);
    QVERIFY(!sticker.reply.ok);
    QVERIFY(sticker.reply.error.contains(QStringLiteral("WebP")));
}

void TestCoreActions::prefetchNeverAsksThePhone()
{
    // Само качающееся фото - wa_download_media_ex с WA_DL_NO_REUPLOAD;
    // нажатое - прежняя wa_download_media, без флагов.
    QScopedPointer<WaClient> c(startClient(nullptr, dir_.path()));
    QVERIFY(c);
    fake::answer("wa_download_media", QString(), QByteArray("C:\\wa\\media\\p.jpg"));
    Answer prefetched;
    c->prefetchMedia(chat(), QStringLiteral("P1"), makeAliveFlag(), c.data(), prefetched.handler());
    QTRY_VERIFY(prefetched.done);
    QCOMPARE(prefetched.reply.text(), QStringLiteral("C:\\wa\\media\\p.jpg"));
    QCOMPARE(fake::lastCall("wa_download_media_ex"), chat() + QStringLiteral("\tP1\t1"));
    QCOMPARE(fake::count("wa_download_media"), 1);

    Answer tapped;
    c->downloadMedia(chat(), QStringLiteral("P2"), c.data(), tapped.handler());
    QTRY_VERIFY(tapped.done);
    QCOMPARE(fake::count("wa_download_media"), 2);
    QCOMPARE(fake::count("wa_download_media_ex"), 1);

    // Стикер ленты нажатием не скачать: его само качающееся телефон просит
    // (флаги 0), в той же очереди.
    Answer sticker;
    c->prefetchMedia(chat(), QStringLiteral("S1"), makeAliveFlag(), c.data(), sticker.handler(), true);
    QTRY_VERIFY(sticker.done);
    QCOMPARE(fake::lastCall("wa_download_media_ex"), chat() + QStringLiteral("\tS1\t0"));
    QCOMPARE(fake::count("wa_download_media_ex"), 2);
}

void TestCoreActions::events()
{
    QScopedPointer<WaClient> c(startClient(nullptr, dir_.path()));
    QVERIFY(c);
    QSignalSpy progress(c.data(), SIGNAL(transferProgress(QString,QString,qint64,qint64)));
    QSignalSpy stickers(c.data(), SIGNAL(stickersChanged()));
    QSignalSpy online(c.data(), SIGNAL(groupOnlineChanged(QString,int)));
    QSignalSpy presence(c.data(), SIGNAL(presenceChanged(QString,QJsonArray)));
    QSignalSpy batch(c.data(), SIGNAL(batchDone()));

    ::fake_hold_events(1);
    fake::push(QByteArray("{\"type\":\"progress\",\"chat\":\"79001111111@s.whatsapp.net\",\"id\":\"DOC1\","
                          "\"done\":65536,\"total\":4194320}"));
    fake::push(QByteArray("{\"type\":\"progress\",\"chat\":\"79001111111@s.whatsapp.net\",\"id\":\"DOC1\","
                          "\"done\":-1,\"total\":4194320}"));
    fake::push(QByteArray("{\"type\":\"stickers\"}"));
    fake::push(QByteArray("{\"type\":\"presence\",\"chat\":\"120363000000000001@g.us\",\"presences\":"
                          "[{\"jid\":\"79002222222@s.whatsapp.net\",\"state\":\"available\",\"online\":3}],\"online\":3}"));
    fake::push(QByteArray("{\"type\":\"presence\",\"chat\":\"79002222222@s.whatsapp.net\",\"presences\":"
                          "[{\"jid\":\"79002222222@s.whatsapp.net\",\"state\":\"composing\"}]}"));
    ::fake_hold_events(0);
    QTRY_COMPARE(batch.count(), 1);

    QCOMPARE(progress.count(), 2);
    QCOMPARE(progress.at(0).at(0).toString(), chat());
    QCOMPARE(progress.at(0).at(1).toString(), QStringLiteral("DOC1"));
    QCOMPARE(progress.at(0).at(2).toLongLong(), qint64(65536));
    QCOMPARE(progress.at(0).at(3).toLongLong(), qint64(4194320));
    QCOMPARE(progress.at(1).at(2).toLongLong(), qint64(-1));
    QCOMPARE(stickers.count(), 1);
    QCOMPARE(online.count(), 1);    // only the group's presence says how many
    QCOMPARE(online.at(0).at(0).toString(), QStringLiteral("120363000000000001@g.us"));
    QCOMPARE(online.at(0).at(1).toInt(), 3);
    QCOMPARE(presence.count(), 2);  // presenceChanged as before, both
}

void TestCoreActions::profileDoesNotHoldActions()
{
    // Фото профиля уходит на сервер внутри вызова: своя очередь выгрузок -
    // текст, набранный следом, не ждёт.
    QScopedPointer<WaClient> c(startClient(nullptr, dir_.path()));
    QVERIFY(c);
    ::fake_hold("wa_update_profile", 1);
    QJsonObject photo;
    photo.insert(QStringLiteral("photo"), QStringLiteral("C:\\wa\\outbox\\me.jpg"));
    Answer profile;
    c->updateProfile(photo, c.data(), profile.handler());
    QTRY_COMPARE(::fake_held_calls("wa_update_profile"), 1);
    Answer text;
    c->sendText(chat(), QStringLiteral("hi"), QString(), c.data(), text.handler());
    QTRY_VERIFY(text.done);
    QVERIFY(!profile.done);
    ::fake_hold("wa_update_profile", 0);
    QTRY_VERIFY(profile.done);
}

void TestCoreActions::cachedPictureDoesNotWaitForTheNetwork()
{
    // Две аватарки ждут сети (обе нитки очереди аватарок заняты): сохранённая
    // всё равно отвечает сразу.
    QScopedPointer<WaClient> c(startClient(nullptr, dir_.path()));
    QVERIFY(c);
    ::fake_hold("wa_profile_picture", 1);
    Answer a1, a2;
    c->profilePicture(QStringLiteral("1@s.whatsapp.net"), false, c.data(), a1.handler());
    c->profilePicture(QStringLiteral("2@s.whatsapp.net"), false, c.data(), a2.handler());
    QTRY_COMPARE(::fake_held_calls("wa_profile_picture"), 2);
    Answer cached;
    c->cachedProfilePicture(chat(), false, c.data(), cached.handler());
    QTRY_VERIFY(cached.done);
    QVERIFY(!a1.done && !a2.done);
    ::fake_hold("wa_profile_picture", 0);
    QTRY_VERIFY(a1.done && a2.done);
}

void TestCoreActions::cancelDoesNotWaitForActions()
{
    // Плохая связь: два запроса к серверу держат оба потока очереди действий
    // (без звука, архив - app-state). «✕» видео всё равно доходит до ядра
    // сразу - своя очередь, а не до минуты за ними.
    QScopedPointer<WaClient> c(startClient(nullptr, dir_.path()));
    QVERIFY(c);
    ::fake_hold("wa_modify_chat", 1);
    QJsonObject mute;
    mute.insert(QStringLiteral("chat"), chat());
    mute.insert(QStringLiteral("muteUntilMs"), 1.0);
    Answer m1, m2;
    c->modifyChat(mute, c.data(), m1.handler());
    c->modifyChat(mute, c.data(), m2.handler());
    QTRY_COMPARE(::fake_held_calls("wa_modify_chat"), 2);
    fake::answerInt("wa_cancel_transfer", QString(), 1);
    Answer cancel;
    c->cancelTransfer(chat(), QStringLiteral("VID1"), c.data(), cancel.handler());
    QTRY_VERIFY(cancel.done);
    QCOMPARE(cancel.reply.value, 1);
    QCOMPARE(fake::lastCall("wa_cancel_transfer"), chat() + QStringLiteral("\tVID1"));
    QVERIFY(!m1.done && !m2.done);
    ::fake_hold("wa_modify_chat", 0);
    QTRY_VERIFY(m1.done && m2.done);
}

void TestCoreActions::withdrawnPrefetchNeverRuns()
{
    // «✕» альбома: само качающееся фото, ещё ждущее очереди (два потока
    // заняты), отзывается - в ядро не идёт, ответа нет; начатое отозвать
    // нельзя (его останавливает ядро), второй раз - тоже нечего.
    QScopedPointer<WaClient> c(startClient(nullptr, dir_.path()));
    QVERIFY(c);
    fake::answer("wa_download_media", QString(), QByteArray("C:\\wa\\media\\p.jpg"));
    ::fake_hold("wa_download_media", 1);
    const AliveFlag alive = makeAliveFlag();
    const JobTicket t1 = makeJobTicket();
    const JobTicket t2 = makeJobTicket();
    const JobTicket t3 = makeJobTicket();
    Answer a1, a2, a3;
    c->prefetchMedia(chat(), QStringLiteral("P1"), alive, c.data(), a1.handler(), false, t1);
    c->prefetchMedia(chat(), QStringLiteral("P2"), alive, c.data(), a2.handler(), false, t2);
    c->prefetchMedia(chat(), QStringLiteral("P3"), alive, c.data(), a3.handler(), false, t3);
    QTRY_COMPARE(::fake_held_calls("wa_download_media"), 2);
    QVERIFY(!withdrawJob(t1));      // уже идёт
    QVERIFY(withdrawJob(t3));       // ждёт - отозвано
    QVERIFY(!withdrawJob(t3));
    QVERIFY(!withdrawJob(JobTicket()));
    ::fake_hold("wa_download_media", 0);
    QTRY_VERIFY(a1.done && a2.done);
    QCOMPARE(a1.reply.text(), QStringLiteral("C:\\wa\\media\\p.jpg"));
    QTest::qWait(150);
    QVERIFY(!a3.done);
    QCOMPARE(fake::count("wa_download_media_ex"), 2);
    QVERIFY(!fake::calls("wa_download_media_ex").join(QLatin1Char('\n')).contains(QStringLiteral("P3")));
}

QTEST_GUILESS_MAIN(TestCoreActions)
#include "tst_coreactions.moc"
