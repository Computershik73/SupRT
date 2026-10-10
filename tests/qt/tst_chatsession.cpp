// client/chatsession: окно переписки против поддельного ядра (Sup
// tst_models messagesPageAndFollow, phoneHistoryPrepends,
// changesDuringLoadDoNotRestart) и то, что перенесено в ui1:
//   * открытие - последняя страница; прокрутка вверх - старшие страницами
//     (за экран до верха), короткая страница - старших нет, тогда - телефон
//     (только у самого верха и когда палец отпущен), его ответ - снова
//     старшие; телефон молчит - снова можно спросить;
//   * пачка истории - перечитывание последней страницы: без дыры - слияние
//     (строки на месте), с дырой - сброс;
//   * живое: новое - в конец и прокрутка, правка - на месте, удаление -
//     прочь (и закрывает ответ на него);
//   * переход к сообщению (Sup jumpTo): в окне - вспышка; вне - окно вокруг,
//     отставшее окно не принимает живых, новее - страницами снизу, своя
//     отправка - к последним; открыть у сообщения (openAt), нет его - как
//     обычно; устаревший ответ на старшие после перехода не вставляется;
//   * вложение, которое не скачалось, - «повторить» в строке и снова по
//     нажатию; голосовое - сыгранное и «0:12 / 0:45»; смайлы по группам и
//     недавние; чат LID слит в номер - открыть заново;
//   * ревью: отставшее окно не отмечает чат прочитанным (до последних);
//     слитый в открытый номер LID - перечитать (читают выше или старшие в
//     пути - слить на месте, без прокрутки и не сбрасывая загрузку; больше
//     страницы новее - окно отстало); переход к фото альбома - к
//     его первой строке; «назад» к открытому у сообщения - последние;
//     нажатие на стикер - загрузка с просьбой к телефону.
//
// Каждый шаг - под зеркалом списка: мост не сбрасывал бы список кроме
// честных сбросов (первая страница, переход, дыра).

#include <QtTest/QtTest>

#include <QtCore/QDir>
#include <QtCore/QTemporaryDir>

#include "chatsession.h"
#include "json/jsonread.h"
#include "log/log.h"
#include "messagemodel.h"
#include "session.h"
#include "settings/settings.h"
#include "support/fake.h"
#include "support/listmirror.h"
#include "support/testutil.h"
#include "text/emoji.h"
#include "wa/coreapi.h"
#include "wa/waclient.h"

using namespace wa;

namespace {

const char kChat[] = "79001234567@s.whatsapp.net";
const qint64 kBase = 1727280000;

QString chat()
{
    return QLatin1String(kChat);
}

QString idOf(int i)
{
    return QStringLiteral("M%1").arg(i, 3, 10, QLatin1Char('0'));
}

QJsonObject msg(int i, bool fromMe = false)
{
    QJsonObject m;
    m.insert(QStringLiteral("chat"), chat());
    m.insert(QStringLiteral("id"), idOf(i));
    m.insert(QStringLiteral("ts"), double(kBase + i * 10));
    m.insert(QStringLiteral("kind"), QStringLiteral("text"));
    m.insert(QStringLiteral("text"), QStringLiteral("сообщение %1").arg(i));
    if (fromMe) {
        m.insert(QStringLiteral("fromMe"), true);
        m.insert(QStringLiteral("status"), 2);
    } else {
        m.insert(QStringLiteral("sender"), chat());
    }
    return m;
}

// Сообщения from..to (включительно) - от новых к старым, как отдаёт ядро.
QJsonArray page(int from, int to)
{
    QJsonArray a;
    for (int i = to; i >= from; --i)
        a.append(msg(i));
    return a;
}

QString latestRule()
{
    return QStringLiteral("\"beforeTs\":0,");
}

QString olderRule(int firstShown)
{
    return QStringLiteral("\"beforeId\":\"") + idOf(firstShown) + QLatin1Char('"');
}

QString aroundRule(int i)
{
    return QStringLiteral("\"aroundId\":\"") + idOf(i) + QLatin1Char('"');
}

QString afterRule(int lastShown)
{
    return QStringLiteral("\"afterId\":\"") + idOf(lastShown) + QLatin1Char('"');
}

QJsonObject messageEvent(const QString &type, const QJsonObject &m)
{
    QJsonObject e = testutil::event(type);
    e.insert(QStringLiteral("chat"), chat());
    e.insert(QStringLiteral("message"), m);
    return e;
}

} // namespace

class TestChatSession : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();
    void cleanup();

    void openShowsLatestPage();
    void scrollUpPrependsOlder();
    void olderScreenAheadPhoneOnlyAtTop();
    void askPhoneThenHistoryLoadsOlder();
    void phoneTimeoutAllowsRetry();
    void mergeWithoutGapKeepsRows();
    void gapResetsWindow();
    void incomingAppendsAndScrolls();
    void updateInPlace();
    void deleteRemovesAndClosesReply();
    void jumpInsideWindowFlashes();
    void jumpOutsideLoadsWindowAround();
    void detachedWindowPagesNewer();
    void sendWhileDetachedReturnsToLatest();
    void staleOlderReplyDroppedAfterJump();
    void openAtMessage();
    void failedMediaRetry();
    void voicePosition();
    void emojiGroupsAndRecent();
    void mergedChatReopens();
    // ревью ui1 и этап «действия»
    void detachedWindowNotRead();
    void mergedIntoOpenChatReloads();
    void mergedWhileReadingAboveStaysInPlace();
    void jumpInFlightSurvivesMergeAtEnd();
    void jumpToAlbumPhotoFlashesLead();
    void pageTarget();
    void stickerTapAsksPhone();

private:
    ChatSession *openChat(const QJsonArray &latest);
    void push(const QJsonObject &event);
    void goOnline();

    QScopedPointer<QTemporaryDir> dir_;
    QScopedPointer<WaSession> session_;
    QPointer<ChatSession> chat_;
};

void TestChatSession::initTestCase()
{
    qRegisterMetaType<QVector<int> >("QVector<int>");
    QString error;
    QVERIFY2(loadCore(&error), qPrintable(error));
}

void TestChatSession::init()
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
}

void TestChatSession::cleanup()
{
    delete chat_.data();
    session_.reset();
    Log::flush();
}

ChatSession *TestChatSession::openChat(const QJsonArray &latest)
{
    fake::answer("wa_get_messages", latestRule(), latest);
    chat_ = session_->openChat(chat());
    chat_->open();
    return chat_.data();
}

void TestChatSession::push(const QJsonObject &event)
{
    QSignalSpy batch(session_->client(), SIGNAL(batchDone()));
    fake::push(event);
    QTRY_VERIFY(batch.count() >= 1);
}

void TestChatSession::goOnline()
{
    push(testutil::stateEvent(QStringLiteral("open"), 0, QString()));
    QVERIFY(session_->client()->isOpen());
}

// ----- страницы -----

void TestChatSession::openShowsLatestPage()
{
    ChatSession *c = openChat(page(61, 100));
    QSignalSpy toEnd(c, SIGNAL(scrollToEndRequested()));
    ListMirror mirror(c->messages(), MessageModel::IdRole);
    QTRY_COMPARE(c->messages()->count(), 40);
    QCOMPARE(c->messages()->at(0).id, idOf(61));
    QCOMPARE(c->messages()->at(39).id, idOf(100));     // новые - внизу
    QVERIFY(toEnd.count() >= 1);
    QVERIFY(!c->emptyHint());
    QVERIFY(!c->hasNewer());
    QCOMPARE(mirror.verify(), QString());
    QCOMPARE(fake::count("wa_get_messages"), 1);
}

void TestChatSession::scrollUpPrependsOlder()
{
    ChatSession *c = openChat(page(61, 100));
    QTRY_COMPARE(c->messages()->count(), 40);
    ListMirror mirror(c->messages(), MessageModel::IdRole);
    const QHash<QString, int> before = mirror.serials();
    fake::answer("wa_get_messages", olderRule(61), page(21, 60));
    c->scrolledNearTop(true, false);
    QTRY_COMPARE(c->messages()->count(), 80);
    QCOMPARE(c->messages()->at(0).id, idOf(21));
    // Старшие - сверху кусками меньше 24, видимое не вставлялось заново.
    QCOMPARE(mirror.stats().bridgeResets(), 0);
    QVERIFY(mirror.stats().maxBlock < 24);
    QCOMPARE(mirror.reinsertedSince(before), QStringList());
    QCOMPARE(mirror.verify(), QString());
    // Короткая страница - старших больше нет: хранилище не спрашивается.
    fake::answer("wa_get_messages", olderRule(21), page(15, 20));
    c->scrolledNearTop(true, false);
    QTRY_COMPARE(c->messages()->count(), 86);
    const int asked = fake::count("wa_get_messages");
    c->scrolledNearTop(true, false);
    QTest::qWait(50);
    QCOMPARE(fake::count("wa_get_messages"), asked);
    QCOMPARE(mirror.verify(), QString());
}

void TestChatSession::olderScreenAheadPhoneOnlyAtTop()
{
    // Sup messageview: хранилище - за экран до верха, телефон - только у
    // самого верха и когда палец отпущен.
    ChatSession *c = openChat(page(95, 100));      // короткая - старших нет
    QTRY_COMPARE(c->messages()->count(), 6);
    goOnline();
    c->scrolledNearTop(false, false);               // экран до верха, отпущен
    c->scrolledNearTop(true, true);                 // у самого верха, ещё ведут
    QTest::qWait(50);
    QCOMPARE(fake::count("wa_fetch_history"), 0);
    fake::answerInt("wa_fetch_history", QString(), 1);
    c->scrolledNearTop(false, true);
    QTRY_COMPARE(fake::count("wa_fetch_history"), 1);
    QTRY_VERIFY(c->olderBusy());
    QCOMPARE(c->olderText(), QStringLiteral("загрузка более ранних сообщений с телефона…"));
}

void TestChatSession::askPhoneThenHistoryLoadsOlder()
{
    // Sup phoneHistoryPrepends: телефон прислал пачку - старшие сверху.
    ChatSession *c = openChat(page(95, 100));
    QTRY_COMPARE(c->messages()->count(), 6);
    goOnline();
    fake::answerInt("wa_fetch_history", QString(), 1);
    c->scrolledNearTop(false, true);
    QTRY_VERIFY(c->olderBusy());
    ListMirror mirror(c->messages(), MessageModel::IdRole);
    fake::answer("wa_get_messages", olderRule(95), page(80, 94));
    QJsonObject history = testutil::event(QStringLiteral("history"));
    history.insert(QStringLiteral("syncType"), 6);
    push(history);
    QTRY_COMPARE(c->messages()->count(), 21);
    QCOMPARE(c->messages()->at(0).id, idOf(80));
    QVERIFY(!c->olderShown());
    QCOMPARE(mirror.stats().bridgeResets(), 0);
    QCOMPARE(mirror.verify(), QString());
}

void TestChatSession::phoneTimeoutAllowsRetry()
{
    ChatSession *c = openChat(page(95, 100));
    QTRY_COMPARE(c->messages()->count(), 6);
    goOnline();
    c->setPhoneTimeout(200);
    fake::answerInt("wa_fetch_history", QString(), 1);
    c->scrolledNearTop(false, true);
    QTRY_COMPARE(fake::count("wa_fetch_history"), 1);
    c->scrolledNearTop(false, true);                // ждём - второй раз не спрашиваем
    QTest::qWait(50);
    QCOMPARE(fake::count("wa_fetch_history"), 1);
    QTRY_COMPARE(c->olderText(), QStringLiteral("телефон не ответил — прокрутите вверх, чтобы спросить снова"));
    QVERIFY(!c->olderBusy());
    c->scrolledNearTop(false, true);
    QTRY_COMPARE(fake::count("wa_fetch_history"), 2);
}

void TestChatSession::mergeWithoutGapKeepsRows()
{
    // Пачка истории - перечитать последнюю страницу через 1,5 с; без дыры -
    // слить: показанное не вставляется заново.
    ChatSession *c = openChat(page(61, 100));
    QTRY_COMPARE(c->messages()->count(), 40);
    ListMirror mirror(c->messages(), MessageModel::IdRole);
    const QHash<QString, int> before = mirror.serials();
    fake::answer("wa_get_messages", latestRule(), page(63, 102));
    push(testutil::event(QStringLiteral("history")));
    QTRY_COMPARE_WITH_TIMEOUT(c->messages()->count(), 42, 5000);
    QCOMPARE(c->messages()->at(41).id, idOf(102));
    QCOMPARE(mirror.reinsertedSince(before), QStringList());
    QCOMPARE(mirror.stats().bridgeResets(), 0);
    QCOMPARE(mirror.verify(), QString());
}

void TestChatSession::gapResetsWindow()
{
    // Перечитанная страница целиком новее показанного - между ними могла
    // быть дыра: читается заново (сброс).
    ChatSession *c = openChat(page(61, 100));
    QTRY_COMPARE(c->messages()->count(), 40);
    ListMirror mirror(c->messages(), MessageModel::IdRole);
    fake::answer("wa_get_messages", latestRule(), page(201, 240));
    push(testutil::event(QStringLiteral("history")));
    QTRY_COMPARE_WITH_TIMEOUT(c->messages()->at(0).id, idOf(201), 5000);
    QCOMPARE(c->messages()->count(), 40);
    QCOMPARE(mirror.stats().resets, 1);
    QCOMPARE(mirror.verify(), QString());
}

// ----- живое -----

void TestChatSession::incomingAppendsAndScrolls()
{
    // Sup messagesPageAndFollow: новое - в конец, страница - к нему.
    ChatSession *c = openChat(page(61, 100));
    QTRY_COMPARE(c->messages()->count(), 40);
    ListMirror mirror(c->messages(), MessageModel::IdRole);
    QSignalSpy toEnd(c, SIGNAL(scrollToEndRequested()));
    push(messageEvent(QStringLiteral("message"), msg(101)));
    QCOMPARE(c->messages()->count(), 41);
    QCOMPARE(c->messages()->at(40).id, idOf(101));
    QCOMPARE(toEnd.count(), 1);
    // Чужой чат - мимо.
    QJsonObject other = msg(102);
    other.insert(QStringLiteral("chat"), QStringLiteral("79009999999@s.whatsapp.net"));
    QJsonObject e = testutil::event(QStringLiteral("message"));
    e.insert(QStringLiteral("chat"), QStringLiteral("79009999999@s.whatsapp.net"));
    e.insert(QStringLiteral("message"), other);
    push(e);
    QCOMPARE(c->messages()->count(), 41);
    QCOMPARE(mirror.stats().bridgeResets(), 0);
    QCOMPARE(mirror.verify(), QString());
}

void TestChatSession::updateInPlace()
{
    ChatSession *c = openChat(page(61, 100));
    QTRY_COMPARE(c->messages()->count(), 40);
    ListMirror mirror(c->messages(), MessageModel::IdRole);
    const QHash<QString, int> before = mirror.serials();
    QJsonObject edited = msg(80);
    edited.insert(QStringLiteral("text"), QStringLiteral("исправлено"));
    edited.insert(QStringLiteral("edited"), true);
    push(messageEvent(QStringLiteral("message_update"), edited));
    QCOMPARE(c->messages()->find(idOf(80))->text, QStringLiteral("исправлено"));
    QVERIFY(c->messages()->find(idOf(80))->edited);
    QCOMPARE(mirror.reinsertedSince(before), QStringList());
    QCOMPARE(mirror.verify(), QString());
    // Неизвестное (старше окна) - не вставляется.
    push(messageEvent(QStringLiteral("message_update"), msg(5)));
    QCOMPARE(c->messages()->count(), 40);
}

void TestChatSession::deleteRemovesAndClosesReply()
{
    ChatSession *c = openChat(page(61, 100));
    QTRY_COMPARE(c->messages()->count(), 40);
    c->startReply(idOf(90));
    QVERIFY(c->replying());
    QJsonObject e = testutil::event(QStringLiteral("message_delete"));
    e.insert(QStringLiteral("chat"), chat());
    e.insert(QStringLiteral("id"), idOf(90));
    push(e);
    QCOMPARE(c->messages()->count(), 39);
    QVERIFY(c->messages()->find(idOf(90)) == nullptr);
    QVERIFY(!c->replying());
}

// ----- переход к сообщению (Sup jumpTo) -----

void TestChatSession::jumpInsideWindowFlashes()
{
    ChatSession *c = openChat(page(61, 100));
    QTRY_COMPARE(c->messages()->count(), 40);
    QSignalSpy jumped(c, SIGNAL(jumped(QString)));
    const int asked = fake::count("wa_get_messages");
    c->jumpTo(idOf(70));
    QCOMPARE(jumped.count(), 1);
    QCOMPARE(jumped.at(0).at(0).toString(), idOf(70));
    QCOMPARE(fake::count("wa_get_messages"), asked);            // уже в окне - не читаем
    MessageModel *m = c->messages();
    QCOMPARE(m->data(m->index(m->indexOf(idOf(70))), MessageModel::FlashRole).toBool(), true);
    // Вспышка гаснет сама (2,5 с).
    QTRY_COMPARE_WITH_TIMEOUT(m->data(m->index(m->indexOf(idOf(70))), MessageModel::FlashRole).toBool(), false, 5000);
}

void TestChatSession::jumpOutsideLoadsWindowAround()
{
    ChatSession *c = openChat(page(161, 200));
    QTRY_COMPARE(c->messages()->count(), 40);
    QSignalSpy jumped(c, SIGNAL(jumped(QString)));
    QSignalSpy newer(c, SIGNAL(newerChanged()));
    // 20 старше, само, 40 новее (целая страница - окно отстало).
    fake::answer("wa_get_messages", aroundRule(50), page(30, 90));
    c->jumpTo(idOf(50));
    QTRY_COMPARE(jumped.count(), 1);
    const QJsonObject q = fake::lastRequest("wa_get_messages");
    QCOMPARE(q.value(QStringLiteral("before")).toInt(), int(ChatSession::kAroundBefore));
    QCOMPARE(q.value(QStringLiteral("after")).toInt(), int(ChatSession::kPageSize));
    QCOMPARE(c->messages()->count(), 61);
    QCOMPARE(c->messages()->at(0).id, idOf(30));
    QVERIFY(c->hasNewer());
    QCOMPARE(newer.count(), 1);
    MessageModel *m = c->messages();
    QCOMPARE(m->data(m->index(m->indexOf(idOf(50))), MessageModel::FlashRole).toBool(), true);
    // Живое в отставшее окно не вставляется (между ними дыра).
    push(messageEvent(QStringLiteral("message"), msg(201)));
    QCOMPARE(c->messages()->count(), 61);
}

void TestChatSession::detachedWindowPagesNewer()
{
    ChatSession *c = openChat(page(161, 200));
    QTRY_COMPARE(c->messages()->count(), 40);
    fake::answer("wa_get_messages", aroundRule(50), page(30, 90));
    c->jumpTo(idOf(50));
    QTRY_VERIFY(c->hasNewer());
    ListMirror mirror(c->messages(), MessageModel::IdRole);
    fake::answer("wa_get_messages", afterRule(90), page(91, 130));
    c->scrolledNearEnd();
    QTRY_COMPARE(c->messages()->count(), 101);
    QCOMPARE(c->messages()->at(100).id, idOf(130));
    QVERIFY(c->hasNewer());                         // снова целая страница
    QVERIFY(mirror.stats().maxBlock < 24);
    QCOMPARE(mirror.stats().bridgeResets(), 0);
    const QJsonObject q = fake::lastRequest("wa_get_messages");
    QCOMPARE(json::num(q, "afterTs"), kBase + 90 * 10);
    // Короткая страница - дошли до последних: окно снова живое.
    fake::answer("wa_get_messages", afterRule(130), page(131, 140));
    c->scrolledNearEnd();
    QTRY_VERIFY(!c->hasNewer());
    QCOMPARE(c->messages()->count(), 111);
    push(messageEvent(QStringLiteral("message"), msg(141)));
    QCOMPARE(c->messages()->count(), 112);
    QCOMPARE(mirror.verify(), QString());
}

void TestChatSession::sendWhileDetachedReturnsToLatest()
{
    ChatSession *c = openChat(page(161, 200));
    QTRY_COMPARE(c->messages()->count(), 40);
    fake::answer("wa_get_messages", aroundRule(50), page(30, 90));
    c->jumpTo(idOf(50));
    QTRY_VERIFY(c->hasNewer());
    // Своё сообщение уже в хранилище, когда ядро ответило: последняя страница с ним.
    fake::answer("wa_send_text", QString(), msg(201, true));
    fake::answer("wa_get_messages", latestRule(), page(162, 201));
    c->setDraft(QStringLiteral("ответ"));
    c->send();
    QTRY_VERIFY(!c->hasNewer());
    QTRY_COMPARE(c->messages()->at(c->messages()->count() - 1).id, idOf(201));
    QCOMPARE(c->messages()->count(), 40);
}

void TestChatSession::staleOlderReplyDroppedAfterJump()
{
    // Sup changesDuringLoadDoNotRestart: ответ на «старше», пришедший после
    // перехода, - от прежнего окна, его не вставлять.
    ChatSession *c = openChat(page(161, 200));
    QTRY_COMPARE(c->messages()->count(), 40);
    fake::answer("wa_get_messages", olderRule(161), page(121, 160));
    fake::answer("wa_get_messages", aroundRule(50), page(30, 90));
    ::fake_hold("wa_get_messages", 1);
    c->scrolledNearTop(true, false);
    QTRY_COMPARE(::fake_held_calls("wa_get_messages"), 1);
    c->jumpTo(idOf(50));
    ::fake_hold("wa_get_messages", 0);
    QTRY_VERIFY(c->hasNewer());
    QTest::qWait(100);
    QCOMPARE(c->messages()->count(), 61);
    QCOMPARE(c->messages()->at(0).id, idOf(30));
    QVERIFY(c->messages()->find(idOf(140)) == nullptr);
}

void TestChatSession::openAtMessage()
{
    // Найденное: чат открывается сразу у сообщения - последняя страница не нужна.
    fake::answer("wa_get_messages", aroundRule(50), page(30, 60));
    chat_ = session_->openChat(chat());
    QSignalSpy jumped(chat_.data(), SIGNAL(jumped(QString)));
    chat_->openAt(idOf(50));
    QTRY_COMPARE(jumped.count(), 1);
    QCOMPARE(chat_->messages()->count(), 31);
    QVERIFY(!chat_->hasNewer());                    // новее - всего десять: это последние
    QCOMPARE(fake::calls("wa_get_messages").size(), 1);
    QVERIFY(!fake::lastCall("wa_get_messages").contains(QStringLiteral("beforeTs")));
    delete chat_.data();

    // Его нет в хранилище - как обычно, последняя страница.
    fake::answer("wa_get_messages", aroundRule(7), QJsonArray());
    fake::answer("wa_get_messages", latestRule(), page(61, 100));
    chat_ = session_->openChat(chat());
    chat_->openAt(idOf(7));
    QTRY_COMPARE(chat_->messages()->count(), 40);
    QCOMPARE(chat_->messages()->at(39).id, idOf(100));
}

// ----- вложения, голосовые, смайлы -----

void TestChatSession::failedMediaRetry()
{
    // Sup tapMedia: не скачалось - «повторить» в строке, нажатие - снова,
    // прошлая неудача забыта.
    QJsonObject p = msg(100);
    p.insert(QStringLiteral("kind"), QStringLiteral("image"));
    QJsonObject media;
    media.insert(QStringLiteral("size"), 2400000);
    p.insert(QStringLiteral("media"), media);
    ChatSession *c = openChat(QJsonArray() << p);
    QTRY_COMPARE(c->messages()->count(), 1);
    goOnline();
    MessageModel *m = c->messages();
    fake::fail("wa_download_media", QString(), QStringLiteral("media gone (410)"));
    c->wantPhoto(idOf(100));                          // само (настройка «фото сами»)
    QTRY_VERIFY(m->at(0).failed);
    QVERIFY(session_->photoFailed(chat(), idOf(100)));
    QSignalSpy photo(c, SIGNAL(photoRequested(QString)));
    QSignalSpy failed(c, SIGNAL(failed(QString,QString)));
    fake::answer("wa_download_media", QString(), QByteArray("C:\\x\\p.jpg"));
    c->openMedia(idOf(100));                          // нажатие на «повторить»
    QCOMPARE(photo.count(), 0);                       // не просмотр, а повтор здесь же
    QVERIFY(!session_->photoFailed(chat(), idOf(100)));
    QTRY_COMPARE(m->at(0).mediaPath, QStringLiteral("C:\\x\\p.jpg"));
    QVERIFY(!m->at(0).failed);
    QCOMPARE(failed.count(), 0);
    // Скачанное - нажатие открывает просмотр.
    c->openMedia(idOf(100));
    QCOMPARE(photo.count(), 1);
}

void TestChatSession::voicePosition()
{
    QJsonObject v = msg(100);
    v.insert(QStringLiteral("kind"), QStringLiteral("ptt"));
    ChatSession *c = openChat(QJsonArray() << v);
    QTRY_COMPARE(c->messages()->count(), 1);
    MessageModel *m = c->messages();
    const int version = m->at(0).version;
    c->voicePosition(idOf(100), 12000, 45000);
    QCOMPARE(m->data(m->index(0), MessageModel::VoiceTimeRole).toString(), QStringLiteral("0:12 / 0:45"));
    QVERIFY(qAbs(m->data(m->index(0), MessageModel::VoicePosRole).toDouble() - 12.0 / 45.0) < 1e-9);
    c->voicePosition(idOf(100), 50000, 45000);        // за концом - до конца
    QCOMPARE(m->data(m->index(0), MessageModel::VoicePosRole).toDouble(), 1.0);
    c->voiceFinished(idOf(100));
    QCOMPARE(m->data(m->index(0), MessageModel::VoicePosRole).toDouble(), -1.0);
    QCOMPARE(m->data(m->index(0), MessageModel::VoiceTimeRole).toString(), QString());
    QCOMPARE(m->at(0).version, version);
}

void TestChatSession::emojiGroupsAndRecent()
{
    ChatSession *c = openChat(QJsonArray());
    // Вкладки: недавние и восемь групп Sup.
    const QStringList tabs = c->emojiTabs();
    QCOMPARE(tabs.size(), 1 + text::emojiGroups().size());
    QCOMPARE(c->emojiGroup(), 0);
    const QStringList defaults = c->emoji();         // недавних нет - ходовые
    QVERIFY(defaults.size() > 20);
    QSignalSpy changed(c, SIGNAL(emojiChanged()));
    c->setEmojiGroup(1);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(c->emoji(), text::emojiGroups().at(0).emoji);
    c->setEmojiGroup(99);                            // за краем - последняя
    QCOMPARE(c->emojiGroup(), text::emojiGroups().size());

    // Недавние: новые первыми, без повторов, не больше 24.
    const QStringList smileys = text::emojiGroups().at(0).emoji;
    for (int i = 0; i < 30; ++i)
        c->emojiPicked(smileys.at(i));
    c->emojiPicked(smileys.at(5));
    const QStringList recent = session_->settings()->recentEmoji();
    QCOMPARE(recent.size(), int(text::kRecentEmoji));
    QCOMPARE(recent.at(0), smileys.at(5));
    QCOMPARE(recent.at(1), smileys.at(29));
    QCOMPARE(recent.count(smileys.at(5)), 1);
    c->setEmojiGroup(0);
    QCOMPARE(c->emoji(), recent);
}

void TestChatSession::mergedChatReopens()
{
    // chat_delete с mergedInto (LID слит в номер): открытый LID-чат - тот
    // же разговор под номером.
    fake::answer("wa_get_messages", latestRule(), QJsonArray());
    chat_ = session_->openChat(QStringLiteral("5550001@lid"));
    chat_->open();
    QSignalSpy reopen(chat_.data(), SIGNAL(reopenAs(QString)));
    QJsonObject e = testutil::event(QStringLiteral("chat_delete"));
    e.insert(QStringLiteral("chat"), QStringLiteral("5550001@lid"));
    e.insert(QStringLiteral("mergedInto"), chat());
    push(e);
    QCOMPARE(reopen.count(), 1);
    QCOMPARE(reopen.at(0).at(0).toString(), chat());
    // Чужое слияние - мимо.
    e.insert(QStringLiteral("chat"), QStringLiteral("5550002@lid"));
    push(e);
    QCOMPARE(reopen.count(), 1);
    // У LID-чата номера нет - и в шапке цифр LID нет: ui3 (Sup) - «не в сети».
    QCOMPARE(chat_->subtitle(), QStringLiteral("нет соединения"));
    goOnline();
    QCOMPARE(chat_->subtitle(), QStringLiteral("не в сети"));
}

// ----- ревью ui1 и этап «действия» -----

void TestChatSession::detachedWindowNotRead()
{
    // Окно у давнего сообщения (новее не загружено) - «прочитано» не уходит:
    // ни при переходе, ни за живое, которое в окно не вставлено. Дошли до
    // последних - уходит.
    ChatSession *c = openChat(page(161, 200));
    QTRY_COMPARE(c->messages()->count(), 40);
    QTRY_COMPARE_WITH_TIMEOUT(fake::count("wa_mark_read"), 1, 3000);    // последние на экране
    fake::answer("wa_get_messages", aroundRule(50), page(30, 90));
    c->jumpTo(idOf(50));
    QTRY_VERIFY(c->hasNewer());
    push(messageEvent(QStringLiteral("message"), msg(201)));
    QTest::qWait(1400);                                 // дольше секунды «прочитано»
    QCOMPARE(fake::count("wa_mark_read"), 1);
    fake::answer("wa_get_messages", afterRule(90), page(91, 100));
    c->scrolledNearEnd();
    QTRY_VERIFY(!c->hasNewer());
    QTRY_COMPARE_WITH_TIMEOUT(fake::count("wa_mark_read"), 2, 3000);
    delete chat_.data();

    // Открыли сразу у давнего (поиск): не отмечается вовсе, пока не «↓».
    ::fake_clear_calls();
    fake::answer("wa_get_messages", aroundRule(50), page(30, 90));
    chat_ = session_->openChat(chat());
    chat_->openAt(idOf(50));
    QTRY_VERIFY(chat_->hasNewer());
    QTest::qWait(1400);
    QCOMPARE(fake::count("wa_mark_read"), 0);
    fake::answer("wa_get_messages", latestRule(), page(161, 200));
    chat_->toLatest();
    QTRY_VERIFY(!chat_->hasNewer());
    QTRY_COMPARE_WITH_TIMEOUT(fake::count("wa_mark_read"), 1, 3000);
}

void TestChatSession::mergedIntoOpenChatReloads()
{
    // Открыт чат номера, в него слит чат LID: его сообщения теперь здесь, а
    // событий о них нет - последняя страница перечитывается и сливается.
    ChatSession *c = openChat(page(61, 100));
    QTRY_COMPARE(c->messages()->count(), 40);
    ListMirror mirror(c->messages(), MessageModel::IdRole);
    const int asked = fake::count("wa_get_messages");
    fake::answer("wa_get_messages", latestRule(), page(63, 102));
    QJsonObject e = testutil::event(QStringLiteral("chat_delete"));
    e.insert(QStringLiteral("chat"), QStringLiteral("5550001@lid"));
    e.insert(QStringLiteral("mergedInto"), chat());
    QSignalSpy reopen(c, SIGNAL(reopenAs(QString)));
    push(e);
    QTRY_COMPARE(c->messages()->count(), 42);
    QCOMPARE(fake::count("wa_get_messages"), asked + 1);
    QCOMPARE(reopen.count(), 0);                        // открыт сам номер - не переоткрывать
    QCOMPARE(mirror.stats().bridgeResets(), 0);
    QCOMPARE(mirror.verify(), QString());

    // Окно отстало - не трогаем (дыра до последних).
    fake::answer("wa_get_messages", aroundRule(20), page(1, 60));
    c->jumpTo(idOf(20));
    QTRY_VERIFY(c->hasNewer());
    const int detached = fake::count("wa_get_messages");
    e.insert(QStringLiteral("chat"), QStringLiteral("5550002@lid"));
    push(e);
    QTest::qWait(50);
    QCOMPARE(fake::count("wa_get_messages"), detached);
}

void TestChatSession::jumpInFlightSurvivesMergeAtEnd()
{
    // Ревью: человек внизу нажал на цитату, и, пока окно перехода читается,
    // в этот чат слился чат LID. Перечитывание не должно сменить поколение:
    // переход доходит (окно вокруг, вспышка).
    ChatSession *c = openChat(page(161, 200));
    QTRY_COMPARE(c->messages()->count(), 40);
    c->setNearEndProbe([]() { return true; });
    QSignalSpy jumped(c, SIGNAL(jumped(QString)));
    fake::answer("wa_get_messages", aroundRule(50), page(30, 90));
    fake::answer("wa_get_messages", latestRule(), page(162, 201));
    ::fake_hold("wa_get_messages", 1);
    c->jumpTo(idOf(50));
    QTRY_COMPARE(::fake_held_calls("wa_get_messages"), 1);
    QJsonObject e = testutil::event(QStringLiteral("chat_delete"));
    e.insert(QStringLiteral("chat"), QStringLiteral("5550009@lid"));
    e.insert(QStringLiteral("mergedInto"), chat());
    push(e);
    ::fake_hold("wa_get_messages", 0);
    QTRY_COMPARE(jumped.count(), 1);
    QCOMPARE(jumped.at(0).at(0).toString(), idOf(50));
    QTRY_VERIFY(c->hasNewer());
    QVERIFY(c->messages()->find(idOf(50)) != nullptr);
}

void TestChatSession::mergedWhileReadingAboveStaysInPlace()
{
    // Ревью: слияние в открытый номер - по правилу historyReload_. Человек
    // читает выше (не у нижнего края): слитое встаёт на место, вниз не
    // прокручивает и список не сбрасывает.
    ChatSession *c = openChat(page(61, 100));
    QTRY_COMPARE(c->messages()->count(), 40);
    bool atEnd = false;
    c->setNearEndProbe([&atEnd]() { return atEnd; });
    ListMirror mirror(c->messages(), MessageModel::IdRole);
    QSignalSpy toEnd(c, SIGNAL(scrollToEndRequested()));
    QJsonObject e = testutil::event(QStringLiteral("chat_delete"));
    e.insert(QStringLiteral("chat"), QStringLiteral("5550001@lid"));
    e.insert(QStringLiteral("mergedInto"), chat());
    fake::answer("wa_get_messages", latestRule(), page(63, 102));
    push(e);
    QTRY_COMPARE(c->messages()->count(), 42);
    QCOMPARE(c->messages()->at(41).id, idOf(102));
    QCOMPARE(toEnd.count(), 0);
    QCOMPARE(mirror.stats().bridgeResets(), 0);

    // Внизу, но старшие в пути (прокрутили к верху короткого списка): их
    // ответ не выбрасывается (поколение то же), и вниз - не прокручивает.
    atEnd = true;
    fake::answer("wa_get_messages", olderRule(61), page(21, 60));
    fake::answer("wa_get_messages", latestRule(), page(65, 104));
    ::fake_hold("wa_get_messages", 1);
    c->scrolledNearTop(true, false);
    QTRY_COMPARE(::fake_held_calls("wa_get_messages"), 1);
    e.insert(QStringLiteral("chat"), QStringLiteral("5550002@lid"));
    push(e);
    ::fake_hold("wa_get_messages", 0);
    QTRY_COMPARE(c->messages()->count(), 84);
    QCOMPARE(c->messages()->at(0).id, idOf(21));
    QCOMPARE(c->messages()->at(83).id, idOf(104));
    QCOMPARE(toEnd.count(), 0);
    QCOMPARE(mirror.stats().bridgeResets(), 0);
    QCOMPARE(mirror.verify(), QString());

    // Слитого больше страницы, и всё новее показанного - не сброс под
    // пальцем: окно теперь отстало, новее - страницами снизу.
    atEnd = false;
    fake::answer("wa_get_messages", latestRule(), page(201, 240));
    e.insert(QStringLiteral("chat"), QStringLiteral("5550003@lid"));
    push(e);
    QTRY_VERIFY(c->hasNewer());
    QCOMPARE(c->messages()->count(), 84);
    QCOMPARE(toEnd.count(), 0);
    QCOMPARE(mirror.stats().bridgeResets(), 0);
    fake::answer("wa_get_messages", afterRule(104), page(201, 240));
    c->scrolledNearEnd();
    QTRY_COMPARE(c->messages()->count(), 124);
    QCOMPARE(mirror.verify(), QString());
    c->setNearEndProbe(std::function<bool ()>());      // atEnd - локальная
}

void TestChatSession::jumpToAlbumPhotoFlashesLead()
{
    // К 3-му фото альбома («показать в чате»): его строка пуста (высота 0) -
    // прокрутка и вспышка у первой строки альбома (Sup: leader(row)).
    QJsonArray latest;
    for (int i = 4; i >= 1; --i) {
        QJsonObject p = msg(100 + i);
        p.insert(QStringLiteral("kind"), QStringLiteral("image"));
        p.insert(QStringLiteral("album"), QStringLiteral("ALB"));
        latest.append(p);
    }
    latest.append(msg(100));
    ChatSession *c = openChat(latest);
    QTRY_COMPARE(c->messages()->count(), 5);
    MessageModel *m = c->messages();
    QVERIFY(m->find(idOf(103))->albumFollower);
    QSignalSpy jumped(c, SIGNAL(jumped(QString)));
    c->jumpTo(idOf(103));
    QCOMPARE(jumped.count(), 1);
    QCOMPARE(jumped.at(0).at(0).toString(), idOf(101));
    QCOMPARE(m->data(m->index(m->indexOf(idOf(101))), MessageModel::FlashRole).toBool(), true);
    QCOMPARE(m->data(m->index(m->indexOf(idOf(103))), MessageModel::FlashRole).toBool(), false);

    // Вне окна - окно вокруг, и там - к первой строке альбома.
    delete chat_.data();
    fake::answer("wa_get_messages", aroundRule(103), latest);
    chat_ = session_->openChat(chat());
    QSignalSpy jumpedAround(chat_.data(), SIGNAL(jumped(QString)));
    chat_->openAt(idOf(103));
    QTRY_COMPARE(jumpedAround.count(), 1);
    QCOMPARE(jumpedAround.at(0).at(0).toString(), idOf(101));
}

void TestChatSession::pageTarget()
{
    // «jid\nid» - открыть у сообщения; «назад» к такой странице - последние
    // (окно у давнего и его вспышка там уже были).
    QString jid;
    QCOMPARE(ChatSession::pageTarget(chat() + QStringLiteral("\n3EB0AA"), false, &jid), QStringLiteral("3EB0AA"));
    QCOMPARE(jid, chat());
    QCOMPARE(ChatSession::pageTarget(chat() + QStringLiteral("\n3EB0AA"), true, &jid), QString());
    QCOMPARE(jid, chat());
    QCOMPARE(ChatSession::pageTarget(chat(), false, &jid), QString());
    QCOMPARE(jid, chat());
    QCOMPARE(ChatSession::pageTarget(QString(), false, &jid), QString());
    QCOMPARE(jid, QString());
}

void TestChatSession::stickerTapAsksPhone()
{
    // Само качающееся телефон не просит (WA_DL_NO_REUPLOAD): стикер с
    // истёкшей ссылкой сам не придёт. Нажатие - просьба человека: обычная
    // загрузка (с повторной выгрузкой телефоном), не дожидаясь неудачи.
    QJsonObject s = msg(100);
    s.insert(QStringLiteral("kind"), QStringLiteral("sticker"));
    QJsonObject media;
    media.insert(QStringLiteral("mime"), QStringLiteral("image/webp"));
    s.insert(QStringLiteral("media"), media);
    QJsonObject t = s;
    t.insert(QStringLiteral("id"), idOf(101));
    ChatSession *c = openChat(QJsonArray() << t << s);
    QTRY_COMPARE(c->messages()->count(), 2);
    goOnline();
    fake::fail("wa_download_media", QString(), QStringLiteral("media link expired (410)"));
    c->wantSticker(idOf(100));                          // сам: без просьбы к телефону
    QTRY_VERIFY(c->messages()->find(idOf(100))->failed);
    QCOMPARE(fake::lastCall("wa_download_media_ex"), chat() + QStringLiteral("\t") + idOf(100) + QStringLiteral("\t1"));
    fake::answer("wa_download_media", QString(), QByteArray("C:\\x\\s.webp"));
    const int automatic = fake::count("wa_download_media_ex");
    c->openMedia(idOf(100));                            // ⟳ - нажатие
    QTRY_COMPARE(c->messages()->find(idOf(100))->mediaPath, QStringLiteral("C:\\x\\s.webp"));
    QCOMPARE(fake::count("wa_download_media_ex"), automatic);   // нажатое - обычная загрузка
    // Ещё не качался (и не неудачный) - нажатие тоже качает.
    c->openMedia(idOf(101));
    QTRY_COMPARE(c->messages()->find(idOf(101))->mediaPath, QStringLiteral("C:\\x\\s.webp"));
    QCOMPARE(fake::count("wa_download_media_ex"), automatic);
}

QTEST_GUILESS_MAIN(TestChatSession)
#include "tst_chatsession.moc"
