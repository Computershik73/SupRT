// core/wa/waclient (+ coreapi, corecall, eventpump) против поддельного ядра.
//
// proxyUrl() - строка прокси для сети BaileysCPP, как WaClient.ProxyUrl в C#
// (Uri.EscapeDataString - percent-encoding UTF-8 всего, кроме A-Z a-z 0-9
// - . _ ~; ожидания - вывод .NET). Остальное - мост к ядру: события по
// типам в сигналы, пачки по 200 (как Pump в C#), журнал ядра мимо окна,
// запросы - тем JSON, что ждёт ядро (docs/core-api.md), ответы - на поток
// окна и только живому получателю. Очереди: выгрузка вложений не держит
// короткие действия, переподключение не ждёт никого, а то, что качается
// само, - ни нажатое человеком, ни (после ухода чата) самого ядра.

#include <QtTest/QtTest>

#include "json/jsonread.h"
#include "log/log.h"
#include "settings/settings.h"
#include "support/fake.h"
#include "support/testutil.h"
#include "wa/coreapi.h"
#include "wa/mediastream.h"
#include "wa/waclient.h"

using namespace wa;

class TestWaClient : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();
    void proxyUrl_data();
    void proxyUrl();
    void options();
    void notCreated();
    void startAndStop();
    void startFails();
    void stateEvents();
    void dataEvents();
    void batches();
    void coreLogGoesToLog();
    void queries();
    void actions();
    void replyErrors();
    void deadReceiver();
    void refreshMe();
    void findOnWhatsApp();
    void sendsDoNotWaitForNetwork();
    void reconnectIsImmediate();
    void userMediaDoesNotWaitForPrefetch();
    void prefetchSkippedWhenOwnerGone();
    // ui1: поиск, медиа чата, квитанции, окно вокруг сообщения; слияние LID
    // и хранилище
    void storeQueries();
    void mergeAndStorageEvents();

private:
    QTemporaryDir dir_;
};

namespace {

// Клиент ядра, запущенный в папке теста.
WaClient *startClient(QObject *parent, const QString &dir)
{
    WaClient *c = new WaClient(parent);
    const bool ok = c->start(dir, WaClient::options(QStringLiteral("Windows"), false, true, true));
    return ok ? c : nullptr;
}

} // namespace

void TestWaClient::initTestCase()
{
    QVERIFY(dir_.isValid());
    QString error;
    QVERIFY2(loadCore(&error), qPrintable(error));
    QVERIFY(coreLoaded());
    QCOMPARE(coreVersion(), QStringLiteral("WaCore 0.0.0 (fake)"));
    Log::open(dir_.path(), QStringLiteral("0.0.0.1"));
    Log::setDetailed(true);
}

void TestWaClient::init()
{
    fake::reset();
}

void TestWaClient::proxyUrl_data()
{
    QTest::addColumn<QString>("host");
    QTest::addColumn<int>("port");
    QTest::addColumn<QString>("type");
    QTest::addColumn<QString>("user");
    QTest::addColumn<QString>("password");
    QTest::addColumn<QString>("expected");

    QTest::newRow("none") << "" << 0 << "http" << "" << "" << "";
    QTest::newRow("blank host") << "   " << 8080 << "http" << "" << "" << "";
    QTest::newRow("no port") << "10.0.0.1" << 0 << "http" << "" << "" << "";
    QTest::newRow("negative port") << "10.0.0.1" << -1 << "http" << "" << "" << "";
    QTest::newRow("http") << "127.0.0.1" << 2080 << "http" << "" << "" << "http://127.0.0.1:2080";
    QTest::newRow("trimmed") << "  proxy.local  " << 3128 << "http" << "" << "" << "http://proxy.local:3128";
    QTest::newRow("https") << "p.example" << 443 << "https" << "" << "" << "https://p.example:443";
    QTest::newRow("socks5 -> socks5h") << "p.example" << 1080 << "socks5" << "" << "" << "socks5h://p.example:1080";
    QTest::newRow("unknown type") << "p.example" << 1080 << "socks4" << "" << "" << "http://p.example:1080";
    QTest::newRow("empty type") << "p.example" << 1080 << "" << "" << "" << "http://p.example:1080";
    QTest::newRow("user") << "h" << 1 << "http" << "user" << "" << "http://user@h:1";
    QTest::newRow("password only") << "h" << 1 << "http" << "" << "secret" << "http://h:1";
    QTest::newRow("escaped") << "h" << 1 << "http" << "us er" << "p@ss:w/rd" << "http://us%20er:p%40ss%3Aw%2Frd@h:1";
    QTest::newRow("unreserved") << "h" << 1 << "http" << "a-b._~" << "a+b=c&d" << "http://a-b._~:a%2Bb%3Dc%26d@h:1";
    QTest::newRow("percent") << "h" << 1 << "http" << "%" << "#?[]" << "http://%25:%23%3F%5B%5D@h:1";
    QTest::newRow("cyrillic") << "h" << 1 << "socks5" << QStringLiteral("пользователь") << ""
                              << "socks5h://%D0%BF%D0%BE%D0%BB%D1%8C%D0%B7%D0%BE%D0%B2%D0%B0%D1%82%D0%B5%D0%BB%D1%8C@h:1";
    QTest::newRow("emoji") << "h" << 1 << "http" << "u" << (QString(QChar(0xD83D)) + QChar(0xDE00))
                           << "http://u:%F0%9F%98%80@h:1";
    QTest::newRow("ipv6") << "::1" << 8080 << "http" << "" << "" << "http://[::1]:8080";
    QTest::newRow("ipv6 bracketed") << "[fe80::1]" << 8080 << "http" << "" << "" << "http://[fe80::1]:8080";
}

void TestWaClient::proxyUrl()
{
    QFETCH(QString, host);
    QFETCH(int, port);
    QFETCH(QString, type);
    QFETCH(QString, user);
    QFETCH(QString, password);
    QFETCH(QString, expected);
    Settings s(dir_.path() + QStringLiteral("\\proxy.ini"));
    s.setProxyHost(host);
    s.setProxyPort(port);
    s.setProxyType(type);
    s.setProxyUser(user);
    s.setProxyPassword(password);
    QCOMPARE(WaClient::proxyUrl(s), expected);
}

void TestWaClient::options()
{
    const QJsonObject o = json::parseObject(WaClient::options(QStringLiteral("Windows Phone"), true, false, true));
    QCOMPARE(o.value(QStringLiteral("browser")).toArray().at(0).toString(), QStringLiteral("Windows Phone"));
    QCOMPARE(o.value(QStringLiteral("browser")).toArray().at(1).toString(), QStringLiteral("Edge"));
    QCOMPARE(o.value(QStringLiteral("logLevel")).toString(), QStringLiteral("debug"));
    QCOMPARE(o.value(QStringLiteral("markOnline")).toBool(), false);
    QCOMPARE(o.value(QStringLiteral("syncFullHistory")).toBool(), true);
    const QJsonObject quiet = json::parseObject(WaClient::options(QStringLiteral("Windows"), false, true, false));
    QCOMPARE(quiet.value(QStringLiteral("logLevel")).toString(), QStringLiteral("info"));
    QCOMPARE(quiet.value(QStringLiteral("syncFullHistory")).toBool(), false);

    WaClient::applyNetwork(QStringLiteral("socks5h://127.0.0.1:2080"), 1);
    QCOMPARE(fake::lastCall("wa_set_proxy_url"), QStringLiteral("socks5h://127.0.0.1:2080"));
    QCOMPARE(fake::lastCall("wa_set_tls_backend"), QStringLiteral("1"));
    WaClient::applyNetwork(QString(), 0);
    QCOMPARE(fake::lastCall("wa_set_proxy_url"), QString());   // "" - напрямую
}

void TestWaClient::notCreated()
{
    // Без клиента ядра вызов отвечает сразу «не подключено» - и всё равно
    // на потоке окна, через очередь событий, а не изнутри вызова.
    WaClient c;
    QVERIFY(!c.isCreated());
    QCOMPARE(c.state(), QStringLiteral("stopped"));
    bool answered = false;
    Reply got;
    c.getChats(false, QString(), &c, [&](const Reply &r) { answered = true; got = r; });
    QVERIFY(!answered);
    QTRY_VERIFY(answered);
    QVERIFY(!got.ok);
    QVERIFY(got.notConnected());
    QCOMPARE(fake::count("wa_get_chats"), 0);
}

void TestWaClient::startAndStop()
{
    ::fake_set_registered(1);
    {
        QScopedPointer<WaClient> c(startClient(nullptr, dir_.path() + QStringLiteral("\\wa")));
        QVERIFY(c);
        QVERIFY(c->isCreated());
        QVERIFY(c->isRegistered());
        QCOMPARE(fake::count("wa_client_create"), 1);
        QCOMPARE(fake::count("wa_client_start"), 1);
        const QStringList create = fake::lastCall("wa_client_create").split(QLatin1Char('\t'));
        QCOMPARE(create.size(), 2);
        QVERIFY(create.at(0).endsWith(QStringLiteral("\\wa")));
        QCOMPARE(json::str(json::parseObject(create.at(1).toUtf8()), "logLevel"), QStringLiteral("info"));
        QVERIFY(c->start(QStringLiteral("elsewhere"), QByteArray()));   // второй раз - ничего
        QCOMPARE(fake::count("wa_client_create"), 1);
    }
    // Уничтожение: соединение остановлено, клиент ядра уничтожен - после насоса.
    QCOMPARE(fake::count("wa_client_stop"), 1);
    QCOMPARE(fake::count("wa_client_destroy"), 1);
}

void TestWaClient::startFails()
{
    ::fake_set_create_error("auth folder is locked");
    WaClient c;
    QVERIFY(!c.start(dir_.path(), QByteArray("{}")));
    QCOMPARE(c.startError(), QStringLiteral("auth folder is locked"));
    QVERIFY(!c.isCreated());
}

void TestWaClient::stateEvents()
{
    QScopedPointer<WaClient> c(startClient(nullptr, dir_.path()));
    QVERIFY(c);
    QSignalSpy states(c.data(), SIGNAL(stateChanged(QString)));
    QSignalSpy qrs(c.data(), SIGNAL(qrReceived(QString)));
    QSignalSpy paired(c.data(), SIGNAL(paired()));

    fake::push(testutil::stateEvent(QStringLiteral("connecting"), 0, QString()));
    QTRY_COMPARE(states.count(), 1);
    QCOMPARE(c->state(), QStringLiteral("connecting"));
    QVERIFY(!c->isRegistered());

    QJsonObject qr = testutil::event(QStringLiteral("qr"));
    qr.insert(QStringLiteral("code"), QStringLiteral("2@abc,def"));
    fake::push(qr);
    QTRY_COMPARE(qrs.count(), 1);
    QCOMPARE(c->qr(), QStringLiteral("2@abc,def"));
    QCOMPARE(c->state(), QStringLiteral("qr"));
    QCOMPARE(states.count(), 2);

    fake::push(testutil::stateEvent(QStringLiteral("waiting"), 428, QStringLiteral("cannot resolve web.whatsapp.com")));
    QTRY_COMPARE(states.count(), 3);
    QCOMPARE(c->stateReason(), 428);
    QCOMPARE(c->stateError(), QStringLiteral("cannot resolve web.whatsapp.com"));
    // Код живёт, пока живо его соединение: разрыв - и он мёртв (Sup: qr
    // очищается на каждом новом соединении и каждом закрытии).
    QCOMPARE(c->qr(), QString());
    fake::push(qr);
    QTRY_COMPARE(qrs.count(), 2);
    QTRY_COMPARE(states.count(), 4);
    fake::push(testutil::stateEvent(QStringLiteral("connecting"), 0, QString()));
    QTRY_COMPARE(states.count(), 5);
    QCOMPARE(c->qr(), QString());
    fake::push(qr);
    QTRY_COMPARE(states.count(), 6);
    fake::push(testutil::stateEvent(QStringLiteral("closed"), 408, QStringLiteral("QR code expired")));
    QTRY_COMPARE(states.count(), 7);
    QCOMPARE(c->qr(), QString());
    states.clear();

    fake::push(testutil::event(QStringLiteral("paired")));
    QTRY_COMPARE(paired.count(), 1);
    QVERIFY(c->isRegistered());

    fake::push(testutil::stateEvent(QStringLiteral("open"), 0, QString()));
    QTRY_COMPARE(states.count(), 1);
    QVERIFY(c->isOpen());
    QCOMPARE(c->qr(), QString());
    QCOMPARE(c->stateReason(), 0);
    QCOMPARE(c->stateError(), QString());

    fake::push(testutil::stateEvent(QStringLiteral("logged_out"), 401, QString()));
    QTRY_COMPARE(states.count(), 2);
    QVERIFY(!c->isRegistered());
    QVERIFY(!c->isOpen());

    // Журнал - как в C#: «соединение: waiting (428) cannot resolve…».
    QVERIFY(Log::recent().contains(QStringLiteral("[net] соединение: waiting (428) cannot resolve web.whatsapp.com")));
    QVERIFY(Log::recent().contains(QStringLiteral("[net] соединение: logged_out (401)")));
    QVERIFY(Log::recent().contains(QStringLiteral("[net] получен QR-код для входа")));
    QVERIFY(Log::recent().contains(QStringLiteral("[net] устройство связано")));
}

void TestWaClient::dataEvents()
{
    QScopedPointer<WaClient> c(startClient(nullptr, dir_.path()));
    QVERIFY(c);
    QSignalSpy me(c.data(), SIGNAL(meChanged()));
    QSignalSpy chat(c.data(), SIGNAL(chatChanged(QJsonObject)));
    QSignalSpy chatDeleted(c.data(), SIGNAL(chatDeleted(QString)));
    QSignalSpy message(c.data(), SIGNAL(messageReceived(QString,QJsonObject,bool)));
    QSignalSpy updated(c.data(), SIGNAL(messageUpdated(QString,QJsonObject)));
    QSignalSpy deleted(c.data(), SIGNAL(messageDeleted(QString,QString)));
    QSignalSpy presence(c.data(), SIGNAL(presenceChanged(QString,QJsonArray)));
    QSignalSpy call(c.data(), SIGNAL(callReceived(QJsonObject)));
    QSignalSpy avatar(c.data(), SIGNAL(avatarChanged(QString)));
    QSignalSpy history(c.data(), SIGNAL(historySynced(QJsonObject)));
    QSignalSpy batch(c.data(), SIGNAL(batchDone()));

    ::fake_hold_events(1);
    fake::push(QStringLiteral("{\"type\":\"me\",\"me\":{\"jid\":\"79000000000@s.whatsapp.net\",\"name\":\"Я\"}}").toUtf8());
    fake::push(testutil::chatEvent(testutil::Chat(QStringLiteral("1@s.whatsapp.net"), QStringLiteral("A"), 100)));
    fake::push(QByteArray("{\"type\":\"chat_delete\",\"chat\":\"2@s.whatsapp.net\"}"));
    fake::push(QByteArray("{\"type\":\"message\",\"chat\":\"1@s.whatsapp.net\",\"message\":{\"id\":\"M1\"},\"notify\":true}"));
    fake::push(QByteArray("{\"type\":\"message_update\",\"chat\":\"1@s.whatsapp.net\",\"message\":{\"id\":\"M1\",\"status\":4}}"));
    fake::push(QByteArray("{\"type\":\"message_delete\",\"chat\":\"1@s.whatsapp.net\",\"id\":\"M1\"}"));
    fake::push(QByteArray("{\"type\":\"presence\",\"chat\":\"1@s.whatsapp.net\",\"presences\":[{\"jid\":\"1@s.whatsapp.net\",\"state\":\"composing\"}]}"));
    fake::push(QByteArray("{\"type\":\"call\",\"id\":\"C1\",\"from\":\"1@s.whatsapp.net\",\"video\":true}"));
    fake::push(QByteArray("{\"type\":\"avatar\",\"jid\":\"1@s.whatsapp.net\"}"));
    fake::push(QByteArray("{\"type\":\"history\",\"messages\":12,\"chats\":3,\"progress\":40,\"syncType\":2}"));
    fake::push(QByteArray("{\"type\":\"something_new\"}"));      // неизвестное - молча мимо
    fake::push(QByteArray("not json"));                          // битое - тоже
    ::fake_hold_events(0);

    QTRY_COMPARE(batch.count(), 1);                              // одна пачка на всё
    QCOMPARE(me.count(), 1);
    QCOMPARE(json::str(c->me(), "name"), QStringLiteral("Я"));
    QCOMPARE(chat.count(), 1);
    QCOMPARE(json::str(chat.at(0).at(0).toJsonObject(), "title"), QStringLiteral("A"));
    QCOMPARE(chatDeleted.at(0).at(0).toString(), QStringLiteral("2@s.whatsapp.net"));
    QCOMPARE(message.count(), 1);
    QCOMPARE(message.at(0).at(0).toString(), QStringLiteral("1@s.whatsapp.net"));
    QCOMPARE(json::str(message.at(0).at(1).toJsonObject(), "id"), QStringLiteral("M1"));
    QCOMPARE(message.at(0).at(2).toBool(), true);
    QCOMPARE(json::num(updated.at(0).at(1).toJsonObject(), "status"), qint64(4));
    QCOMPARE(deleted.at(0).at(1).toString(), QStringLiteral("M1"));
    QCOMPARE(presence.at(0).at(1).toJsonArray().size(), 1);
    QCOMPARE(json::str(call.at(0).at(0).toJsonObject(), "id"), QStringLiteral("C1"));
    QCOMPARE(avatar.at(0).at(0).toString(), QStringLiteral("1@s.whatsapp.net"));
    QCOMPARE(json::num(history.at(0).at(0).toJsonObject(), "progress"), qint64(40));
    QVERIFY(Log::recent().contains(QStringLiteral("[net] история: сообщений 12, чатов 3, 40%")));
}

void TestWaClient::batches()
{
    // 450 событий разом - пачки 200, 200, 50 (Pump в C#: не больше 200, и
    // накопленное уходит, как только ядро замолчало).
    QScopedPointer<WaClient> c(startClient(nullptr, dir_.path()));
    QVERIFY(c);
    QVector<int> sizes;
    int inBatch = 0;
    connect(c.data(), &WaClient::chatChanged, this, [&inBatch](const QJsonObject &) { ++inBatch; });
    connect(c.data(), &WaClient::batchDone, this, [&sizes, &inBatch]() { sizes.append(inBatch); inBatch = 0; });

    ::fake_hold_events(1);
    for (int i = 0; i < 450; ++i)
        fake::push(testutil::chatEvent(testutil::Chat(QStringLiteral("%1@s.whatsapp.net").arg(i), QStringLiteral("c"), 100 + i)));
    ::fake_hold_events(0);
    QTRY_COMPARE(sizes.size(), 3);
    QCOMPARE(sizes.at(0), 200);
    QCOMPARE(sizes.at(1), 200);
    QCOMPARE(sizes.at(2), 50);
    disconnect(c.data(), nullptr, this, nullptr);
}

void TestWaClient::coreLogGoesToLog()
{
    // Строки журнала ядра пишутся с потока событий и до окна не доходят.
    QScopedPointer<WaClient> c(startClient(nullptr, dir_.path()));
    QVERIFY(c);
    QSignalSpy batch(c.data(), SIGNAL(batchDone()));
    fake::push(QByteArray("{\"type\":\"log\",\"level\":\"warn\",\"text\":\"noise frame dropped\"}"));
    QTRY_VERIFY(Log::recent().contains(QStringLiteral("[core] warn noise frame dropped")));
    QTRY_COMPARE(::fake_pending_events(), 0);
    QTest::qWait(100);
    QCOMPARE(batch.count(), 0);
}

void TestWaClient::queries()
{
    QScopedPointer<WaClient> c(startClient(nullptr, dir_.path()));
    QVERIFY(c);
    fake::answer("wa_get_chats", fake::key("archived", true), QByteArray("[{\"jid\":\"a@s.whatsapp.net\"}]"));
    Reply got;
    bool done = false;
    c->getChats(true, QStringLiteral("Иван"), c.data(), [&](const Reply &r) { got = r; done = true; });
    QTRY_VERIFY(done);
    QVERIFY(got.ok);
    QCOMPARE(got.array().size(), 1);
    const QJsonObject q = fake::lastRequest("wa_get_chats");
    QCOMPARE(q.value(QStringLiteral("archived")).toBool(), true);
    QCOMPARE(q.value(QStringLiteral("limit")).toInt(), 500);
    QCOMPARE(q.value(QStringLiteral("search")).toString(), QStringLiteral("Иван"));

    done = false;
    c->getMessages(QStringLiteral("a@s.whatsapp.net"), 1727280000LL, QStringLiteral("3EB0"), 40, c.data(),
                   [&](const Reply &r) { got = r; done = true; });
    QTRY_VERIFY(done);
    QCOMPARE(fake::lastCall("wa_get_messages"),
             QStringLiteral("{\"beforeId\":\"3EB0\",\"beforeTs\":1727280000,\"chat\":\"a@s.whatsapp.net\",\"limit\":40}"));

    done = false;
    c->getContacts(QStringLiteral("Ан"), c.data(), [&](const Reply &r) { got = r; done = true; });
    QTRY_VERIFY(done);
    QCOMPARE(fake::lastCall("wa_get_contacts"), QStringLiteral("Ан"));

    done = false;
    c->profilePicture(QStringLiteral("a@s.whatsapp.net"), true, c.data(), [&](const Reply &r) { got = r; done = true; });
    QTRY_VERIFY(done);
    QVERIFY(got.ok);
    QCOMPARE(got.text(), QString());               // аватарки нет - пустой путь, не ошибка
    QCOMPARE(fake::lastCall("wa_profile_picture"), QStringLiteral("a@s.whatsapp.net\t1"));
}

void TestWaClient::actions()
{
    QScopedPointer<WaClient> c(startClient(nullptr, dir_.path()));
    QVERIFY(c);
    int answered = 0;
    const ReplyHandler count = [&answered](const Reply &) { ++answered; };

    QJsonObject mute;
    mute.insert(QStringLiteral("chat"), QStringLiteral("a@s.whatsapp.net"));
    mute.insert(QStringLiteral("muteUntilMs"), double(1793000000123LL));
    c->modifyChat(mute, c.data(), count);
    c->sendText(QStringLiteral("a@s.whatsapp.net"), QStringLiteral("Привет\nмир"), QString(), c.data(), count);
    c->react(QStringLiteral("a@s.whatsapp.net"), QStringLiteral("M1"), false, QStringLiteral("b@s.whatsapp.net"),
             QString(QChar(0x2764)), c.data(), count);
    c->deleteMessage(QStringLiteral("a@s.whatsapp.net"), QStringLiteral("M1"), true, QString(), 1727280000LL, true,
                     c.data(), count);
    c->forward(QStringLiteral("a@s.whatsapp.net"), QStringList() << QStringLiteral("M1") << QStringLiteral("M2"),
               QStringLiteral("c@g.us"), c.data(), count);
    c->markRead(QStringLiteral("a@s.whatsapp.net"), c.data(), count);
    c->sendPresence(QStringLiteral("a@s.whatsapp.net"), QStringLiteral("composing"), c.data(), count);
    c->createGroup(QStringLiteral("Группа"), QStringList() << QStringLiteral("a@s.whatsapp.net"), c.data(), count);
    c->reconnectNow();
    QTRY_COMPARE(answered, 8);

    QCOMPARE(fake::lastCall("wa_modify_chat"), QStringLiteral("{\"chat\":\"a@s.whatsapp.net\",\"muteUntilMs\":1793000000123}"));
    QCOMPARE(fake::lastRequest("wa_send_text").value(QStringLiteral("text")).toString(), QStringLiteral("Привет\nмир"));
    QCOMPARE(fake::lastRequest("wa_send_text").value(QStringLiteral("quotedId")).toString(), QString());
    QCOMPARE(fake::lastRequest("wa_send_reaction").value(QStringLiteral("emoji")).toString(), QString(QChar(0x2764)));
    QCOMPARE(fake::lastRequest("wa_send_reaction").value(QStringLiteral("fromMe")).toBool(), false);
    QCOMPARE(fake::lastCall("wa_delete_message"),
             QStringLiteral("{\"chat\":\"a@s.whatsapp.net\",\"forEveryone\":true,\"fromMe\":true,\"id\":\"M1\",\"sender\":\"\",\"ts\":1727280000}"));
    QCOMPARE(fake::lastCall("wa_forward_messages"),
             QStringLiteral("{\"chat\":\"a@s.whatsapp.net\",\"ids\":[\"M1\",\"M2\"],\"to\":\"c@g.us\"}"));
    QCOMPARE(fake::lastCall("wa_mark_read"), QStringLiteral("a@s.whatsapp.net"));
    QCOMPARE(fake::lastCall("wa_send_presence"), QStringLiteral("a@s.whatsapp.net\tcomposing"));
    QCOMPARE(fake::lastRequest("wa_create_group").value(QStringLiteral("subject")).toString(), QStringLiteral("Группа"));
    QTRY_COMPARE(fake::count("wa_client_reconnect_now"), 1);
}

void TestWaClient::replyErrors()
{
    QScopedPointer<WaClient> c(startClient(nullptr, dir_.path()));
    QVERIFY(c);
    fake::fail("wa_modify_chat", QString(), QStringLiteral("not connected"));
    fake::fail("wa_get_chats", QString(), QStringLiteral("database is locked"));
    fake::answerInt("wa_fetch_history", QString(), 1);
    Reply modify, chats, history;
    int answered = 0;
    c->modifyChat(QJsonObject(), c.data(), [&](const Reply &r) { modify = r; ++answered; });
    c->getChats(false, QString(), c.data(), [&](const Reply &r) { chats = r; ++answered; });
    c->fetchHistory(QStringLiteral("a@s.whatsapp.net"), c.data(), [&](const Reply &r) { history = r; ++answered; });
    QTRY_COMPARE(answered, 3);
    QVERIFY(!modify.ok);
    QCOMPARE(modify.value, -1);
    QCOMPARE(modify.error, QStringLiteral("not connected"));
    QVERIFY(modify.notConnected());
    QVERIFY(!chats.ok);
    QCOMPARE(chats.error, QStringLiteral("database is locked"));
    QVERIFY(!chats.notConnected());
    QVERIFY(chats.array().isEmpty());
    QVERIFY(history.ok);
    QCOMPARE(history.value, 1);
}

void TestWaClient::deadReceiver()
{
    // Ответ получателю, которого уже нет (страница ушла), не выполняется.
    QScopedPointer<WaClient> c(startClient(nullptr, dir_.path()));
    QVERIFY(c);
    ::fake_hold("wa_get_chat", 1);
    QObject *page = new QObject;
    bool ran = false;
    c->getChat(QStringLiteral("a@s.whatsapp.net"), page, [&ran](const Reply &) { ran = true; });
    QTRY_COMPARE(::fake_held_calls("wa_get_chat"), 1);
    delete page;
    ::fake_hold("wa_get_chat", 0);
    bool after = false;
    c->getChat(QStringLiteral("b@s.whatsapp.net"), c.data(), [&after](const Reply &) { after = true; });
    QTRY_VERIFY(after);               // та же очередь: первый ответ уже пришёл бы
    QVERIFY(!ran);
}

void TestWaClient::refreshMe()
{
    QScopedPointer<WaClient> c(startClient(nullptr, dir_.path()));
    QVERIFY(c);
    fake::answer("wa_get_me", QString(), QStringLiteral("{\"jid\":\"79000000000@s.whatsapp.net\",\"lid\":\"5@lid\",\"name\":\"Илья\"}").toUtf8());
    QSignalSpy me(c.data(), SIGNAL(meChanged()));
    bool done = false;
    c->refreshMe(nullptr, [&done](const Reply &) { done = true; });
    QTRY_VERIFY(done);
    QCOMPARE(me.count(), 1);
    QCOMPARE(json::str(c->me(), "lid"), QStringLiteral("5@lid"));
}

void TestWaClient::findOnWhatsApp()
{
    QScopedPointer<WaClient> c(startClient(nullptr, dir_.path()));
    QVERIFY(c);
    fake::answer("wa_on_whatsapp", QStringLiteral("79001234567"),
                 QByteArray("[{\"jid\":\"79001234567@s.whatsapp.net\",\"exists\":true}]"));
    fake::answer("wa_on_whatsapp", QStringLiteral("79009999999"),
                 QByteArray("[{\"jid\":\"79009999999@s.whatsapp.net\",\"exists\":false}]"));
    QString found = QStringLiteral("?");
    c->findOnWhatsApp(QStringLiteral("79001234567"), c.data(), [&found](const Reply &r) { found = r.text(); });
    QTRY_COMPARE(found, QStringLiteral("79001234567@s.whatsapp.net"));
    QCOMPARE(fake::lastCall("wa_on_whatsapp"), QStringLiteral("[\"79001234567\"]"));
    found = QStringLiteral("?");
    c->findOnWhatsApp(QStringLiteral("79009999999"), c.data(), [&found](const Reply &r) { found = r.text(); });
    QTRY_COMPARE(found, QString());
}

void TestWaClient::sendsDoNotWaitForNetwork()
{
    // Очередь отправки (этап «действия»: wa_send_* - только строка «ещё не
    // ушло», выгружает ядро само) - один поток: отправки по порядку вызовов,
    // и одна держит следующую. Правка, «прочитано», «печатает…», реакция,
    // удаление, чат, пересылка и состав группы её не ждут, новая группа и
    // свой профиль (выгрузки) - тоже.
    QScopedPointer<WaClient> c(startClient(nullptr, dir_.path()));
    QVERIFY(c);
    ::fake_hold("wa_send_media", 1);
    int uploads = 0;
    c->sendMedia(QJsonObject(), c.data(), [&uploads](const Reply &) { ++uploads; });
    c->sendMedia(QJsonObject(), c.data(), [&uploads](const Reply &) { ++uploads; });
    QTRY_COMPARE(::fake_held_calls("wa_send_media"), 1);
    QTest::qWait(50);
    QCOMPARE(::fake_held_calls("wa_send_media"), 1);       // второе - за первым, не рядом

    int answered = 0;
    const ReplyHandler count = [&answered](const Reply &) { ++answered; };
    const QString chat = QStringLiteral("a@s.whatsapp.net");
    bool texted = false;
    c->sendText(chat, QStringLiteral("ещё текст"), QString(), c.data(), [&texted](const Reply &) { texted = true; });
    c->editMessage(chat, QStringLiteral("M1"), QStringLiteral("правка"), c.data(), count);
    c->markRead(chat, c.data(), count);
    c->sendPresence(chat, QStringLiteral("composing"), c.data(), count);
    c->react(chat, QStringLiteral("M1"), false, chat, QString(QChar(0x2764)), c.data(), count);
    c->deleteMessage(chat, QStringLiteral("M1"), true, QString(), 1727280000LL, false, c.data(), count);
    QJsonObject pin;
    pin.insert(QStringLiteral("chat"), chat);
    pin.insert(QStringLiteral("pin"), true);
    c->modifyChat(pin, c.data(), count);
    c->forward(chat, QStringList() << QStringLiteral("M1"), QStringLiteral("c@g.us"), c.data(), count);
    c->getGroup(QStringLiteral("c@g.us"), c.data(), count);
    bool grouped = false;
    c->createGroup(QStringLiteral("Группа"), QStringList() << chat, c.data(),
                   [&grouped](const Reply &) { grouped = true; });
    QTRY_COMPARE(answered, 8);
    QTRY_VERIFY(grouped);
    QCOMPARE(uploads, 0);
    QVERIFY(!texted);                                       // текст - за вложениями, по порядку
    QCOMPARE(fake::count("wa_send_text"), 0);

    ::fake_hold("wa_send_media", 0);
    QTRY_COMPARE(uploads, 2);
    QTRY_VERIFY(texted);

    // Наоборот: оба потока действий заняты сервером (состав группы, правка) -
    // текст, вложение и «повторить» отвечают сразу: строка ввода не ждёт.
    ::fake_hold("wa_get_group", 1);
    ::fake_hold("wa_edit_message", 1);
    c->getGroup(QStringLiteral("c@g.us"), c.data(), ReplyHandler());
    c->editMessage(chat, QStringLiteral("M1"), QStringLiteral("ещё правка"), c.data(), ReplyHandler());
    QTRY_COMPARE(::fake_held_calls("wa_get_group") + ::fake_held_calls("wa_edit_message"), 2);
    int sent = 0;
    const ReplyHandler countSent = [&sent](const Reply &) { ++sent; };
    c->sendText(chat, QStringLiteral("не ждёт"), QString(), c.data(), countSent);
    c->sendMedia(QJsonObject(), c.data(), countSent);
    c->sendSticker(chat, QStringLiteral("C:\\x\\s.webp"), QString(), c.data(), countSent);
    c->resend(chat, QStringLiteral("M9"), c.data(), countSent);
    QTRY_COMPARE(sent, 4);
    ::fake_hold("wa_get_group", 0);
    ::fake_hold("wa_edit_message", 0);
}

void TestWaClient::reconnectIsImmediate()
{
    // Переподключение не в очереди: ядро только будит цикл соединения, и
    // ждать выгрузки ему незачем.
    QScopedPointer<WaClient> c(startClient(nullptr, dir_.path()));
    QVERIFY(c);
    ::fake_hold("wa_send_media", 1);
    c->sendMedia(QJsonObject(), c.data(), ReplyHandler());
    c->sendMedia(QJsonObject(), c.data(), ReplyHandler());
    c->sendMedia(QJsonObject(), c.data(), ReplyHandler());
    QTRY_COMPARE(::fake_held_calls("wa_send_media"), 1);   // очередь отправки - один поток
    c->reconnectNow();
    QCOMPARE(fake::count("wa_client_reconnect_now"), 1);      // сразу, этим вызовом
    // Так же «сеть вернулась» и «впереди ли приложение»: отметка ядру, не
    // очередь (две очереди действий переставили бы «в сети» и «не в сети»).
    c->networkUp();
    QCOMPARE(fake::count("wa_client_network_up"), 1);
    c->setForeground(false, true);
    c->setForeground(true, false);
    QCOMPARE(fake::calls("wa_client_set_foreground"), QStringList() << QStringLiteral("0\t1") << QStringLiteral("1\t0"));
    ::fake_hold("wa_send_media", 0);
    QTRY_COMPARE(fake::count("wa_send_media"), 3);

    // Без клиента ядра - ничего (и не падает).
    WaClient none;
    none.reconnectNow();
    none.networkUp();
    none.setForeground(true, true);
    QCOMPARE(fake::count("wa_client_reconnect_now"), 1);
    QCOMPARE(fake::count("wa_client_network_up"), 1);
    QCOMPARE(fake::count("wa_client_set_foreground"), 2);

    // Выход: 0 - WhatsApp сказали, 1 - только здесь (ответ - как есть).
    fake::answerInt("wa_client_logout", QString(), 1);
    Reply out;
    bool done = false;
    c->logout(c.data(), [&](const Reply &r) { out = r; done = true; });
    QTRY_VERIFY(done);
    QVERIFY(out.ok);
    QCOMPARE(out.value, 1);
}

void TestWaClient::userMediaDoesNotWaitForPrefetch()
{
    // Фото и стикеры, которые качаются сами, заняли свою очередь; нажатое
    // голосовое, кодирование записи и поток видео - в другой и не ждут.
    QScopedPointer<WaClient> c(startClient(nullptr, dir_.path()));
    QVERIFY(c);
    fake::answer("wa_voice_wav", QString(), QByteArray("C:\\a.wav"));
    fake::answer("wa_voice_encode", QString(), QByteArray("{\"seconds\":3}"));
    fake::answer("wa_stream_info", QString(), QByteArray("{\"size\":1000}"));
    ::fake_hold("wa_download_media", 1);
    const AliveFlag alive = makeAliveFlag();
    int prefetched = 0;
    for (int i = 0; i < 4; ++i) {
        c->prefetchMedia(QStringLiteral("a@s.whatsapp.net"), QStringLiteral("P%1").arg(i), alive, c.data(),
                         [&prefetched](const Reply &) { ++prefetched; });
    }
    QTRY_COMPARE(::fake_held_calls("wa_download_media"), 2);

    QString wav;
    bool encoded = false;
    bool streamed = false;
    c->voiceWav(QStringLiteral("a@s.whatsapp.net"), QStringLiteral("V1"), c.data(),
                [&wav](const Reply &r) { wav = r.text(); });
    c->encodeVoice(QStringLiteral("C:\\r.wav"), QStringLiteral("C:\\r.ogg"), c.data(),
                   [&encoded](const Reply &r) { encoded = r.ok; });
    c->openStream(QStringLiteral("a@s.whatsapp.net"), QStringLiteral("V2"), c.data(),
                  [&streamed](const std::shared_ptr<StreamSource> &source, const QString &) {
        streamed = source != nullptr;
        closeSource(source);
    });
    QTRY_COMPARE(wav, QStringLiteral("C:\\a.wav"));
    QTRY_VERIFY(encoded);
    QTRY_VERIFY(streamed);
    QCOMPARE(prefetched, 0);

    ::fake_hold("wa_download_media", 0);
    QTRY_COMPARE(prefetched, 4);
    QCOMPARE(fake::count("wa_download_media"), 4);
    QTRY_COMPARE(fake::count("wa_stream_close"), 1);
}

void TestWaClient::prefetchSkippedWhenOwnerGone()
{
    // Чат закрыли (флаг погашен), пока его загрузки ждали очереди: уже
    // начатые доходят и отвечают, не начатые в ядро не идут вовсе.
    QScopedPointer<WaClient> c(startClient(nullptr, dir_.path()));
    QVERIFY(c);
    ::fake_hold("wa_download_media", 1);
    const AliveFlag alive = makeAliveFlag();
    int answered = 0;
    for (int i = 0; i < 5; ++i) {
        c->prefetchMedia(QStringLiteral("a@s.whatsapp.net"), QStringLiteral("S%1").arg(i), alive, c.data(),
                         [&answered](const Reply &) { ++answered; });
    }
    QTRY_COMPARE(::fake_held_calls("wa_download_media"), 2);
    alive->storeRelease(0);
    ::fake_hold("wa_download_media", 0);
    QTRY_COMPARE(answered, 2);
    QTest::qWait(100);
    QCOMPARE(answered, 2);
    QCOMPARE(fake::count("wa_download_media"), 2);

    // Нажатое человеком (без флага) идёт всегда.
    bool user = false;
    c->downloadMedia(QStringLiteral("a@s.whatsapp.net"), QStringLiteral("S9"), c.data(),
                     [&user](const Reply &) { user = true; });
    QTRY_VERIFY(user);
    QCOMPARE(fake::count("wa_download_media"), 3);
}

// ----- ui1 -----

void TestWaClient::storeQueries()
{
    // docs/core-api.md, «Хранилище»: JSON запросов - как ждёт ядро, ключи
    // по алфавиту (QJsonDocument), числа - цифрами.
    QScopedPointer<WaClient> c(startClient(nullptr, dir_.path()));
    QVERIFY(c);
    Reply got;
    bool done = false;
    c->getMessagesAround(QStringLiteral("a@s.whatsapp.net"), QStringLiteral("3EB0"), 20, 40, c.data(),
                         [&](const Reply &r) { got = r; done = true; });
    QTRY_VERIFY(done);
    QVERIFY(got.ok);
    QCOMPARE(fake::lastCall("wa_get_messages"),
             QStringLiteral("{\"after\":40,\"aroundId\":\"3EB0\",\"before\":20,\"chat\":\"a@s.whatsapp.net\"}"));

    done = false;
    c->getMessagesAfter(QStringLiteral("a@s.whatsapp.net"), 1727280000LL, QStringLiteral("3EB1"), 40, c.data(),
                        [&](const Reply &r) { got = r; done = true; });
    QTRY_VERIFY(done);
    QCOMPARE(fake::lastCall("wa_get_messages"),
             QStringLiteral("{\"afterId\":\"3EB1\",\"afterTs\":1727280000,\"chat\":\"a@s.whatsapp.net\",\"limit\":40}"));

    done = false;
    fake::answer("wa_search_messages", QString(), QByteArray("[{\"chat\":\"a@s.whatsapp.net\",\"id\":\"M1\"}]"));
    c->searchMessages(QStringLiteral("встреча"), QString(), 0, QString(), 50, c.data(),
                      [&](const Reply &r) { got = r; done = true; });
    QTRY_VERIFY(done);
    QCOMPARE(got.array().size(), 1);
    const QJsonObject s1 = fake::lastRequest("wa_search_messages");
    QCOMPARE(s1.value(QStringLiteral("query")).toString(), QStringLiteral("встреча"));
    QCOMPARE(s1.value(QStringLiteral("chat")).toString(), QString());
    QCOMPARE(s1.value(QStringLiteral("limit")).toInt(), 50);
    QVERIFY(fake::lastCall("wa_search_messages").contains(QStringLiteral("\"beforeTs\":0")));

    done = false;
    c->getChatMedia(QStringLiteral("a@s.whatsapp.net"), QStringLiteral("files"), 1727280000LL, QStringLiteral("3EB2"), 60,
                    c.data(), [&](const Reply &r) { got = r; done = true; });
    QTRY_VERIFY(done);
    QCOMPARE(fake::lastCall("wa_get_chat_media"),
             QStringLiteral("{\"beforeId\":\"3EB2\",\"beforeTs\":1727280000,\"chat\":\"a@s.whatsapp.net\",\"kind\":\"files\",\"limit\":60}"));

    done = false;
    c->getReceipts(QStringLiteral("g@g.us"), QStringLiteral("3EB3"), c.data(), [&](const Reply &r) { got = r; done = true; });
    QTRY_VERIFY(done);
    QVERIFY(got.ok);
    QCOMPARE(fake::lastCall("wa_get_receipts"), QStringLiteral("g@g.us	3EB3"));
}

void TestWaClient::mergeAndStorageEvents()
{
    // chat_delete с mergedInto: сначала «слит», потом «удалён» - слушатель
    // слияния не примет удаление за удаление чата. storage - по тексту.
    QScopedPointer<WaClient> c(startClient(nullptr, dir_.path()));
    QVERIFY(c);
    QStringList order;
    connect(c.data(), &WaClient::chatMerged, this, [&order](const QString &chat, const QString &into) {
        order << QStringLiteral("merged ") + chat + QStringLiteral(" ") + into;
    });
    connect(c.data(), &WaClient::chatDeleted, this, [&order](const QString &chat) {
        order << QStringLiteral("deleted ") + chat;
    });
    QSignalSpy storage(c.data(), SIGNAL(storageChanged(QString)));
    QSignalSpy batch(c.data(), SIGNAL(batchDone()));
    ::fake_hold_events(1);
    fake::push(QByteArray("{\"type\":\"chat_delete\",\"chat\":\"5@lid\",\"mergedInto\":\"79005550005@s.whatsapp.net\"}"));
    fake::push(QByteArray("{\"type\":\"chat_delete\",\"chat\":\"6@s.whatsapp.net\"}"));
    fake::push(QByteArray("{\"type\":\"storage\",\"error\":\"full\"}"));
    fake::push(QByteArray("{\"type\":\"storage\",\"error\":\"\"}"));
    ::fake_hold_events(0);
    QTRY_COMPARE(batch.count(), 1);
    QCOMPARE(order, QStringList() << QStringLiteral("merged 5@lid 79005550005@s.whatsapp.net")
                                  << QStringLiteral("deleted 5@lid") << QStringLiteral("deleted 6@s.whatsapp.net"));
    QCOMPARE(storage.count(), 2);
    QCOMPARE(storage.at(0).at(0).toString(), QStringLiteral("full"));
    QCOMPARE(storage.at(1).at(0).toString(), QString());
    QVERIFY(Log::recent().contains(QStringLiteral("[app] хранилище: full")));
    disconnect(c.data(), nullptr, this, nullptr);
}

QTEST_GUILESS_MAIN(TestWaClient)
#include "tst_waclient.moc"
