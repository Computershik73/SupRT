// client/session: WaSession - контекст "wa" страниц входа и главной - против
// поддельного ядра: события ядра по сценарию, ответы на запросы - заготовки.
//
// Тексты сверяются с C#-приложением дословно:
//   плашка главной     - MainPage.OnState / ClosedText / OnHistory;
//   статус входа       - LoginPage.OnState / OnQr / OnRequestCode;
//   системная строка   - Ui/SystemTray.cs;
//   «WHATSAPP ✉ 2»     - MainPage.UpdateUnreadMark;
//   «печатает…»        - MainPage.OnPresence.
// И поведение списков: события "chat" правят их на месте, архив и обратно,
// поиск по открытой вкладке и отброс устаревших ответов, перечитывание после
// истории и после открытия соединения, команды строк по jid.
//
// За списком чатов всё время следит ListMirror - правила моста (без
// перемещений и layoutChanged, без вставок по 24 строки) проверяются на всём
// пути, а не на отдельном вызове модели.

#include <QtTest/QtTest>

#include "avatarcache.h"
#include "json/jsonread.h"
#include "log/log.h"
#include "session.h"
#include "settings/settings.h"
#include "settingsview.h"
#include "support/fake.h"
#include "support/listmirror.h"
#include "support/testutil.h"
#include "text/names.h"
#include "wa/coreapi.h"
#include "wa/waclient.h"

using namespace wa;
using testutil::Chat;

class TestSession : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();
    void cleanup();

    void startUnregistered();
    void startOnPhone();
    void startRegisteredLoadsChats();
    void startWithProxy();
    void startFails();
    void noLocalState();
    void connectionTexts_data();
    void connectionTexts();
    void qrFlow();
    void loggedOut();
    void loggedOutReasonStays();
    void historyBannerAndTray();
    void historyOnPhone();
    void historyResetOnDisconnect();
    void historyReloadsChats();
    void openReloadsChats();
    void chatEvents();
    void archiveAndBack();
    void unreadMark();
    void commands();
    void commandFailures();
    void search();
    void staleSearchReplyDropped();
    void contactsTab();
    void typingPresence();
    void pairingCode();
    void meAndVersions();
    void avatarEvent();
    void bridgeRulesThroughout();

    // соединение: привязка, сеть, «впереди»
    void pairingCodeGuards();
    void networkUpAndReconnect();
    void foregroundReachesCore();
    void loginShownRetriesExpiredCodes();
    // ui1: плашка хранилища, поиск по сообщениям, недавние поиски
    void storageBanner();
    void searchMessagesLink();
    void searchHistory();

private:
    WaSession *startSession(bool registered, bool phone = false);
    void push(const QJsonObject &event);
    void pushState(const QString &state, int reason = 0, const QString &error = QString());

    QScopedPointer<QTemporaryDir> dir_;
    QScopedPointer<WaSession> session_;
};

namespace {

QString jid(int i)
{
    return QStringLiteral("7900%1@s.whatsapp.net").arg(i, 7, 10, QLatin1Char('0'));
}

const qint64 kBase = 1727280000;

// Запрос списка чатов, как его составляет WaClient::getChats (ключи по алфавиту).
QString chatsQuery(bool archived, const QString &search)
{
    return QStringLiteral("{\"archived\":%1,\"limit\":500,\"search\":\"%2\"}")
        .arg(archived ? QStringLiteral("true") : QStringLiteral("false")).arg(search);
}

QJsonArray chats(int from, int count)
{
    QJsonArray out;
    for (int i = from; i < from + count; ++i)
        out.append(Chat(jid(i), QStringLiteral("Чат %1").arg(i), kBase - i * 60).json());
    return out;
}

// Архив - с отметкой archived, как его отдаёт ядро.
QJsonArray archive(int from, int count)
{
    QJsonArray out;
    for (int i = from; i < from + count; ++i)
        out.append(Chat(jid(i), QStringLiteral("Чат %1").arg(i), kBase - i * 60).archived().json());
    return out;
}

void answerChats(const QJsonArray &list, const QJsonArray &archived, const QString &search = QString())
{
    fake::answer("wa_get_chats", chatsQuery(false, search), list);
    fake::answer("wa_get_chats", chatsQuery(true, search), archived);
}

int chatQueries()
{
    return fake::count("wa_get_chats");
}

} // namespace

void TestSession::initTestCase()
{
    qRegisterMetaType<QVector<int> >("QVector<int>");
    QString error;
    QVERIFY2(loadCore(&error), qPrintable(error));
}

void TestSession::init()
{
    fake::reset();
    dir_.reset(new QTemporaryDir);
    QVERIFY(dir_->isValid());
    Log::open(dir_->path(), QStringLiteral("0.2.0.7"));
    Log::setDetailed(true);
}

void TestSession::cleanup()
{
    session_.reset();
    Log::flush();
}

WaSession *TestSession::startSession(bool registered, bool phone)
{
    ::fake_set_registered(registered ? 1 : 0);
    session_.reset(new WaSession);
    session_->setLocalFolder(QDir::toNativeSeparators(dir_->path()));
    session_->setAppVersion(QStringLiteral("0.2.0.7"));
    session_->setPhone(phone);
    if (!session_->start())
        return nullptr;
    return session_.data();
}

void TestSession::push(const QJsonObject &event)
{
    QSignalSpy batch(session_->client(), SIGNAL(batchDone()));
    fake::push(event);
    QTRY_VERIFY(batch.count() >= 1);
}

void TestSession::pushState(const QString &state, int reason, const QString &error)
{
    push(testutil::stateEvent(state, reason, error));
}

void TestSession::startUnregistered()
{
    WaSession *s = startSession(false);
    QVERIFY(s);
    QVERIFY(!s->registered());
    QCOMPARE(s->loginStatus(), QStringLiteral("Соединение с WhatsApp…"));
    QVERIFY(s->canRequestCode());
    QCOMPARE(s->state(), QStringLiteral("stopped"));
    QVERIFY(!s->connected());
    QVERIFY(s->qrWaiting());
    QCOMPARE(s->banner(), QString());
    QCOMPARE(s->trayText(), QString());
    QCOMPARE(s->trayProgress(), -1.0);
    QTest::qWait(50);
    QCOMPARE(chatQueries(), 0);                         // без привязки списка нет
    // Сеть - до соединения: прокси нет, TLS по умолчанию.
    QCOMPARE(fake::lastCall("wa_set_proxy_url"), QString());
    QCOMPARE(fake::lastCall("wa_set_tls_backend"), QStringLiteral("0"));
    const QStringList create = fake::lastCall("wa_client_create").split(QLatin1Char('\t'));
    QCOMPARE(create.at(0), QDir::toNativeSeparators(dir_->path()) + QStringLiteral("\\wa"));
    const QJsonObject options = json::parseObject(create.at(1).toUtf8());
    QCOMPARE(options.value(QStringLiteral("browser")).toArray().at(0).toString(), QStringLiteral("Windows"));
    QCOMPARE(options.value(QStringLiteral("syncFullHistory")).toBool(), true);
    QCOMPARE(options.value(QStringLiteral("markOnline")).toBool(), true);
    QVERIFY(Log::recent().contains(QStringLiteral("[net] сеть: напрямую, TLS 0")));
    QVERIFY(Log::recent().contains(QStringLiteral("[app] ядро: WaCore 0.0.0 (fake), данные в ")));
}

void TestSession::startOnPhone()
{
    WaSession *s = startSession(false, true);
    QVERIFY(s);
    const QJsonObject options = json::parseObject(fake::lastCall("wa_client_create").section(QLatin1Char('\t'), 1).toUtf8());
    QCOMPARE(options.value(QStringLiteral("browser")).toArray().at(0).toString(), QStringLiteral("Windows Phone"));
}

void TestSession::startRegisteredLoadsChats()
{
    answerChats(chats(0, 3), archive(10, 1));
    WaSession *s = startSession(true);
    QVERIFY(s);
    QVERIFY(s->registered());
    QTRY_COMPARE(s->archived()->count(), 1);
    QCOMPARE(s->chats()->count(), 3);
    QCOMPARE(s->chats()->jidAt(0), jid(0));
    QCOMPARE(s->archived()->jidAt(0), jid(10));
    QVERIFY(!s->chatsHint());
    // Порядок запросов: сначала чаты, потом архив, оба - с пустым поиском.
    QCOMPARE(fake::calls("wa_get_chats"), QStringList() << chatsQuery(false, QString()) << chatsQuery(true, QString()));
    QCOMPARE(s->chatTitle(jid(1)), QStringLiteral("Чат 1"));
    QCOMPARE(s->chatTitle(jid(10)), QStringLiteral("Чат 10"));
    QCOMPARE(s->chatTitle(QStringLiteral("79005556677@s.whatsapp.net")), QStringLiteral("+7 900 555-66-77"));
    QVERIFY(s->chatArchived(jid(10)));
    QVERIFY(!s->chatArchived(jid(0)));
}

void TestSession::startWithProxy()
{
    {
        Settings settings(dir_->path() + QStringLiteral("\\settings.ini"));
        settings.setProxyHost(QStringLiteral("10.0.0.1"));
        settings.setProxyPort(1080);
        settings.setProxyType(QStringLiteral("socks5"));
        settings.setProxyUser(QStringLiteral("user"));
        settings.setProxyPassword(QStringLiteral("s3cret!"));
        settings.setTlsBackend(2);
        settings.setDetailedLog(true);
        settings.setShowOnline(false);
    }
    WaSession *s = startSession(false);
    QVERIFY(s);
    QCOMPARE(fake::lastCall("wa_set_proxy_url"), QStringLiteral("socks5h://user:s3cret%21@10.0.0.1:1080"));
    QCOMPARE(fake::lastCall("wa_set_tls_backend"), QStringLiteral("2"));
    // В журнал - без имени и пароля.
    QVERIFY(Log::recent().contains(QStringLiteral("[net] сеть: socks5h://10.0.0.1:1080, TLS 2")));
    QVERIFY(!Log::recent().contains(QStringLiteral("s3cret")));
    const QJsonObject options = json::parseObject(fake::lastCall("wa_client_create").section(QLatin1Char('\t'), 1).toUtf8());
    QCOMPARE(options.value(QStringLiteral("logLevel")).toString(), QStringLiteral("debug"));
    QCOMPARE(options.value(QStringLiteral("markOnline")).toBool(), false);
}

void TestSession::startFails()
{
    ::fake_set_create_error("store.db is corrupt");
    QVERIFY(!startSession(false));
    QCOMPARE(session_->startError(), QStringLiteral("store.db is corrupt"));
    QVERIFY(Log::recent().contains(QStringLiteral("[app] ОШИБКА ядро не запустилось — store.db is corrupt")));
    QVERIFY(!session_->canRequestCode());
}

void TestSession::noLocalState()
{
    session_.reset(new WaSession);
    QVERIFY(!session_->start());
    QCOMPARE(session_->startError(), QStringLiteral("no LocalState"));
    QCOMPARE(fake::count("wa_client_create"), 0);
}

void TestSession::connectionTexts_data()
{
    QTest::addColumn<bool>("phone");
    QTest::addColumn<QString>("state");
    QTest::addColumn<int>("reason");
    QTest::addColumn<QString>("error");
    QTest::addColumn<QString>("banner");
    QTest::addColumn<QString>("login");
    QTest::addColumn<QString>("tray");
    QTest::addColumn<bool>("hint");

    const QString initialLogin = QStringLiteral("Соединение с WhatsApp…");
    const QString tap = QStringLiteral(" — нажмите, чтобы подключиться");

    QTest::newRow("connecting") << false << "connecting" << 0 << ""
        << QStringLiteral("соединение…") << initialLogin << QStringLiteral("соединение…") << false;
    QTest::newRow("connecting phone") << true << "connecting" << 0 << ""
        << QString() << initialLogin << QStringLiteral("соединение…") << false;
    QTest::newRow("waiting") << false << "waiting" << 428 << "cannot resolve web.whatsapp.com"
        << QStringLiteral("нет связи с WhatsApp, повтор… (нажмите, чтобы сейчас)")
        << QStringLiteral("Нет связи с сервером, повтор…\n(cannot resolve web.whatsapp.com)")
        << QStringLiteral("нет связи, повтор…") << true;
    QTest::newRow("waiting no error") << true << "waiting" << 0 << ""
        << QStringLiteral("нет связи с WhatsApp, повтор… (нажмите, чтобы сейчас)")
        << QStringLiteral("Нет связи с сервером, повтор…") << QStringLiteral("нет связи, повтор…") << true;
    QTest::newRow("closed 440") << false << "closed" << 440 << ""
        << (QStringLiteral("Сессию открыли на другом устройстве") + tap)
        << QStringLiteral("Соединение закрыто") << QString() << false;
    QTest::newRow("closed 405") << false << "closed" << 405 << "client version is outdated"
        << (QStringLiteral("WhatsApp отклонил версию клиента") + tap)
        << QStringLiteral("Соединение закрыто\n(client version is outdated)") << QString() << false;
    QTest::newRow("closed 403") << true << "closed" << 403 << ""
        << (QStringLiteral("Доступ запрещён сервером") + tap)
        << QStringLiteral("Соединение закрыто") << QString() << false;
    QTest::newRow("closed 500") << false << "closed" << 500 << ""
        << (QStringLiteral("Соединение закрыто (500)") + tap)
        << QStringLiteral("Соединение закрыто") << QString() << false;
    QTest::newRow("closed no reason") << false << "closed" << 0 << ""
        << (QStringLiteral("Соединение закрыто (0)") + tap)
        << QStringLiteral("Соединение закрыто") << QString() << false;
    QTest::newRow("open") << false << "open" << 0 << ""
        << QString() << initialLogin << QString() << false;
    // Стёртая сессия говорит, почему (Sup, session/policy.cpp).
    QTest::newRow("logged_out 401") << false << "logged_out" << 401 << "logged out on the phone"
        << QString() << QStringLiteral("Устройство отвязано на телефоне. Ждём новый код…") << QString() << false;
    QTest::newRow("logged_out 403") << false << "logged_out" << 403 << "WhatsApp refused this account"
        << QString()
        << QStringLiteral("WhatsApp отказал этой учётной записи (403) — проверьте номер в WhatsApp на телефоне. Ждём новый код…")
        << QString() << false;
    QTest::newRow("logged_out 411") << false << "logged_out" << 411 << ""
        << QString() << QStringLiteral("Сессия больше не действительна. Ждём новый код…") << QString() << false;
    QTest::newRow("logged_out 419") << false << "logged_out" << 419 << ""
        << QString() << QStringLiteral("Сессия больше не действительна. Ждём новый код…") << QString() << false;
    QTest::newRow("logged_out own") << false << "logged_out" << 401 << "logout"
        << QString() << QStringLiteral("Вы вышли. Ждём новый код…") << QString() << false;
    QTest::newRow("logged_out here only") << false << "logged_out" << 0 << "logout-local"
        << QString()
        << QStringLiteral("Вы вышли, но телефон не ответил: удалите это устройство в «Связанных устройствах» на телефоне. Ждём новый код…")
        << QString() << false;
    QTest::newRow("logged_out no reason") << false << "logged_out" << 0 << ""
        << QString() << QStringLiteral("Устройство отвязано. Ждём новый код…") << QString() << false;
    // Коды кончились, пока никто не смотрел: на странице входа - нажать.
    QTest::newRow("closed 408 login") << false << "closed" << 408 << "QR code expired"
        << (QStringLiteral("Соединение закрыто (408)") + tap)
        << QStringLiteral("Код устарел — нажмите на него, чтобы получить новый.") << QString() << false;
    QTest::newRow("stopped") << false << "stopped" << 0 << ""
        << QString() << initialLogin << QString() << false;
}

void TestSession::connectionTexts()
{
    QFETCH(bool, phone);
    QFETCH(QString, state);
    QFETCH(int, reason);
    QFETCH(QString, error);
    QFETCH(QString, banner);
    QFETCH(QString, login);
    QFETCH(QString, tray);
    QFETCH(bool, hint);

    WaSession *s = startSession(false, phone);
    QVERIFY(s);
    QSignalSpy stateChanged(s, SIGNAL(stateChanged()));
    pushState(state, reason, error);
    QCOMPARE(stateChanged.count(), 1);
    QCOMPARE(s->state(), state);
    QCOMPARE(s->connected(), state == QLatin1String("open"));
    QCOMPARE(s->banner(), banner);
    QCOMPARE(s->loginStatus(), login);
    QCOMPARE(s->trayText(), tray);
    QCOMPARE(s->trayProgress(), -1.0);
    QCOMPARE(s->networkHint(), hint);
}

void TestSession::qrFlow()
{
    WaSession *s = startSession(false);
    QVERIFY(s);
    QSignalSpy qrChanged(s, SIGNAL(qrChanged()));
    QSignalSpy opened(s, SIGNAL(opened()));
    pushState(QStringLiteral("waiting"), 428, QStringLiteral("timeout"));
    QVERIFY(s->networkHint());

    QJsonObject qr = testutil::event(QStringLiteral("qr"));
    qr.insert(QStringLiteral("code"), QStringLiteral("2@AbC,dEf,123"));
    push(qr);
    QCOMPARE(s->qr(), QStringLiteral("2@AbC,dEf,123"));
    QVERIFY(!s->qrWaiting());
    QVERIFY(qrChanged.count() >= 1);
    QVERIFY(!s->networkHint());                          // код пришёл - сеть есть
    QCOMPARE(s->loginStatus(), QStringLiteral("Код обновляется сам, раз в двадцать секунд."));
    QCOMPARE(s->state(), QStringLiteral("qr"));

    // Новое соединение - старый код мёртв: с экрана, и снова «соединение».
    const int changes = qrChanged.count();
    pushState(QStringLiteral("connecting"));
    QCOMPARE(s->qr(), QString());
    QVERIFY(s->qrWaiting());
    QVERIFY(qrChanged.count() > changes);
    QCOMPARE(s->loginStatus(), QStringLiteral("Соединение с WhatsApp…"));
    // Разрыв и «закрыто» - тоже; «закрыто» - без кольца ожидания (кода не будет).
    push(qr);
    pushState(QStringLiteral("waiting"), 428);
    QCOMPARE(s->qr(), QString());
    push(qr);
    pushState(QStringLiteral("closed"), 408, QStringLiteral("QR code expired"));
    QCOMPARE(s->qr(), QString());
    QVERIFY(!s->qrWaiting());
    push(qr);
    QCOMPARE(s->qr(), QStringLiteral("2@AbC,dEf,123"));

    answerChats(chats(0, 2), QJsonArray());
    push(testutil::event(QStringLiteral("paired")));
    QVERIFY(s->registered());
    pushState(QStringLiteral("open"));
    QCOMPARE(opened.count(), 1);
    QVERIFY(s->qrWaiting());                             // код больше не нужен
    QCOMPARE(s->qr(), QString());
    QVERIFY(s->connected());
    QCOMPARE(s->banner(), QString());
    QTRY_COMPARE(s->chats()->count(), 2);
}

void TestSession::loggedOut()
{
    QJsonArray list = chats(0, 2);
    list.append(Chat(jid(2), QStringLiteral("Чат 2"), kBase - 120).unread(3).json());
    answerChats(list, archive(10, 1));
    WaSession *s = startSession(true);
    QVERIFY(s);
    pushState(QStringLiteral("open"));
    QTRY_COMPARE(s->archived()->count(), 1);
    QCOMPARE(s->chats()->count(), 3);
    QCOMPARE(s->unreadMark(), QStringLiteral("1"));
    s->setTab(WaSession::ContactsTab);
    QTRY_COMPARE(fake::count("wa_get_contacts"), 1);
    s->notePhotoFailed(jid(1), QStringLiteral("p1"));
    push(json::parseObject(QStringLiteral(
        "{\"type\":\"presence\",\"chat\":\"%1\",\"presences\":[{\"jid\":\"%1\",\"state\":\"composing\"}]}").arg(jid(0)).toUtf8()));

    QSignalSpy loggedOut(s, SIGNAL(loggedOut()));
    QSignalSpy qrChanged(s, SIGNAL(qrChanged()));
    QSignalSpy cleared(s, SIGNAL(notificationsCleared()));
    QSignalSpy failed(s, SIGNAL(failed(QString,QString)));
    // Ядро стёрло хранилище: списки теперь пустые.
    answerChats(QJsonArray(), QJsonArray());
    pushState(QStringLiteral("logged_out"), 401, QStringLiteral("logged out on the phone"));
    QCOMPARE(loggedOut.count(), 1);
    QVERIFY(qrChanged.count() >= 1);
    QCOMPARE(cleared.count(), 1);                         // уведомления старой учётной записи - прочь
    // Не свой выход: почему - один раз диалогом (человек вдруг на странице входа).
    QCOMPARE(failed.count(), 1);
    QCOMPARE(failed.at(0).at(0).toString(), QStringLiteral("Нужно войти снова"));
    QCOMPARE(failed.at(0).at(1).toString(), QStringLiteral("Устройство отвязано на телефоне."));
    QVERIFY(!s->registered());
    QVERIFY(s->qrWaiting());
    QCOMPARE(s->loginStatus(), QStringLiteral("Устройство отвязано на телефоне. Ждём новый код…"));
    // Списки и отметки отвязанной учётной записи - из памяти сразу, а не со следующим входом.
    QTRY_COMPARE(s->chats()->count(), 0);
    QTRY_COMPARE(s->archived()->count(), 0);
    QCOMPARE(s->unreadMark(), QString());
    QTRY_COMPARE(fake::count("wa_get_contacts"), 2);      // контакты были открыты - и они
    QVERIFY(!s->photoFailed(jid(1), QStringLiteral("p1")));

    // Свой выход, телефону не сказали: что сделать на телефоне - диалогом.
    pushState(QStringLiteral("logged_out"), 0, QStringLiteral("logout-local"));
    QCOMPARE(failed.count(), 2);
    QCOMPARE(failed.at(1).at(0).toString(), QStringLiteral("Вы вышли"));
    QVERIFY(failed.at(1).at(1).toString().contains(QStringLiteral("«Связанных устройствах»")));
    // Свой выход, телефону сказали: ничего лишнего.
    pushState(QStringLiteral("logged_out"), 401, QStringLiteral("logout"));
    QCOMPARE(failed.count(), 2);
    QCOMPARE(s->loginStatus(), QStringLiteral("Вы вышли. Ждём новый код…"));
}

void TestSession::loggedOutReasonStays()
{
    // Ядро после отвязки сразу соединяется снова: «connecting» приходит
    // следом за «logged_out» (часто той же пачкой), и причина не должна
    // пропадать мгновенно. Она держится первой строкой, пока первый новый код
    // не пробудет на экране срок, или пока человек сам не возьмётся за вход.
    answerChats(QJsonArray(), QJsonArray());
    WaSession *s = startSession(true);
    QVERIFY(s);
    s->setLoginReasonHold(150);
    pushState(QStringLiteral("open"));
    const QString reason = QStringLiteral("WhatsApp отказал этой учётной записи (403) — проверьте номер в WhatsApp на телефоне.");
    const QString waiting = reason + QStringLiteral(" Ждём новый код…");
    const QString codeText = QStringLiteral("Код обновляется сам, раз в двадцать секунд.");
    QJsonObject qr = testutil::event(QStringLiteral("qr"));
    qr.insert(QStringLiteral("code"), QStringLiteral("2@AbC,dEf,123"));

    {
        // Одной пачкой, как шлёт ядро.
        QSignalSpy batch(s->client(), SIGNAL(batchDone()));
        ::fake_hold_events(1);
        fake::push(testutil::stateEvent(QStringLiteral("logged_out"), 403, QStringLiteral("WhatsApp refused this account")));
        fake::push(testutil::stateEvent(QStringLiteral("connecting"), 0, QString()));
        ::fake_hold_events(0);
        QTRY_VERIFY(batch.count() >= 1);
        QTRY_COMPARE(::fake_pending_events(), 0);
    }
    QCOMPARE(s->state(), QStringLiteral("connecting"));
    QCOMPARE(s->loginStatus(), waiting);
    // Нет связи - под причиной; снова соединение - снова «ждём».
    pushState(QStringLiteral("waiting"), 428, QStringLiteral("timeout"));
    QCOMPARE(s->loginStatus(), reason + QStringLiteral("\nНет связи с сервером, повтор…\n(timeout)"));
    pushState(QStringLiteral("connecting"));
    QCOMPARE(s->loginStatus(), waiting);
    // Первый код - под причиной, ещё срок; потом только код.
    push(qr);
    QCOMPARE(s->loginStatus(), reason + QLatin1Char('\n') + codeText);
    push(qr);                                             // смена кода срок не продлевает
    QTRY_COMPARE(s->loginStatus(), codeText);

    // Человек сам взялся за вход - причина прочитана: нажатие на QR...
    s->setLoginReasonHold(60000);
    pushState(QStringLiteral("logged_out"), 401, QStringLiteral("logged out on the phone"));
    pushState(QStringLiteral("connecting"));
    push(qr);
    QCOMPARE(s->loginStatus(), QStringLiteral("Устройство отвязано на телефоне.\n") + codeText);
    s->reconnectNow();
    QCOMPARE(s->loginStatus(), codeText);
    // ...или код по номеру.
    pushState(QStringLiteral("logged_out"), 401, QStringLiteral("logout"));
    pushState(QStringLiteral("connecting"));
    QCOMPARE(s->loginStatus(), QStringLiteral("Вы вышли. Ждём новый код…"));
    s->requestCode();
    QCOMPARE(s->loginStatus(), QStringLiteral("Номер целиком, с кодом страны."));
    pushState(QStringLiteral("connecting"));
    QCOMPARE(s->loginStatus(), QStringLiteral("Соединение с WhatsApp…"));
    // Вошли снова - причины нет и после следующей отвязки... до неё.
    pushState(QStringLiteral("logged_out"), 403, QStringLiteral("WhatsApp refused this account"));
    push(testutil::event(QStringLiteral("paired")));
    pushState(QStringLiteral("open"));
    pushState(QStringLiteral("waiting"), 428, QString());
    QCOMPARE(s->loginStatus(), QStringLiteral("Нет связи с сервером, повтор…"));
}

void TestSession::historyBannerAndTray()
{
    WaSession *s = startSession(true);
    QVERIFY(s);
    pushState(QStringLiteral("open"));
    QSignalSpy tray(s, SIGNAL(trayChanged()));
    push(QJsonObject(json::parseObject("{\"type\":\"history\",\"messages\":120,\"chats\":7,\"progress\":37,\"syncType\":2}")));
    QCOMPARE(s->banner(), QStringLiteral("загружается история с телефона… 37%"));
    QCOMPARE(s->trayText(), QStringLiteral("история с телефона… 37%"));
    QCOMPARE(s->trayProgress(), 0.37);
    QCOMPARE(tray.count(), 1);
    push(QJsonObject(json::parseObject("{\"type\":\"history\",\"messages\":5,\"chats\":1,\"progress\":100}")));
    QCOMPARE(s->banner(), QString());
    QCOMPARE(s->trayText(), QString());
    QCOMPARE(s->trayProgress(), -1.0);
    push(QJsonObject(json::parseObject("{\"type\":\"history\",\"messages\":5,\"chats\":1,\"progress\":64}")));
    push(QJsonObject(json::parseObject("{\"type\":\"history\",\"messages\":5,\"chats\":1,\"syncType\":6}")));
    QCOMPARE(s->banner(), QString());                    // без хода загрузки - плашка прочь (открыто)
    QCOMPARE(s->trayText(), QString());
}

void TestSession::historyOnPhone()
{
    // На телефоне ход загрузки - только в системной строке.
    WaSession *s = startSession(true, true);
    QVERIFY(s);
    pushState(QStringLiteral("open"));
    push(QJsonObject(json::parseObject("{\"type\":\"history\",\"messages\":1,\"chats\":1,\"progress\":12}")));
    QCOMPARE(s->banner(), QString());
    QCOMPARE(s->trayText(), QStringLiteral("история с телефона… 12%"));
    QCOMPARE(s->trayProgress(), 0.12);
}

void TestSession::historyResetOnDisconnect()
{
    WaSession *s = startSession(true, true);
    QVERIFY(s);
    pushState(QStringLiteral("open"));
    push(QJsonObject(json::parseObject("{\"type\":\"history\",\"messages\":1,\"chats\":1,\"progress\":50}")));
    QCOMPARE(s->trayText(), QStringLiteral("история с телефона… 50%"));
    pushState(QStringLiteral("waiting"));
    QCOMPARE(s->trayText(), QStringLiteral("нет связи, повтор…"));
    pushState(QStringLiteral("connecting"));
    QCOMPARE(s->trayText(), QStringLiteral("соединение…"));
    pushState(QStringLiteral("open"));
    QCOMPARE(s->trayText(), QString());                  // старый ход загрузки не всплывает
}

void TestSession::historyReloadsChats()
{
    answerChats(chats(0, 3), QJsonArray());
    WaSession *s = startSession(true);
    QVERIFY(s);
    QTRY_COMPARE(chatQueries(), 2);
    answerChats(chats(0, 5), QJsonArray());
    // Пачки истории - список перечитывается один раз, после паузы в 1,5 с.
    for (int i = 0; i < 3; ++i)
        push(QJsonObject(json::parseObject("{\"type\":\"history\",\"messages\":50,\"chats\":5,\"progress\":10}")));
    QTest::qWait(500);
    QCOMPARE(chatQueries(), 2);
    QTRY_COMPARE(s->chats()->count(), 5);
    QCOMPARE(chatQueries(), 4);
}

void TestSession::openReloadsChats()
{
    // После (пере)подключения список перечитывается: у ядра нет «изменений с».
    answerChats(chats(0, 2), QJsonArray());
    WaSession *s = startSession(true);
    QVERIFY(s);
    QTRY_COMPARE(chatQueries(), 2);
    answerChats(chats(0, 4), QJsonArray());
    pushState(QStringLiteral("open"));
    QTRY_COMPARE(s->chats()->count(), 4);
    pushState(QStringLiteral("waiting"));
    pushState(QStringLiteral("open"));
    QTRY_COMPARE(chatQueries(), 6);
}

void TestSession::chatEvents()
{
    answerChats(chats(0, 4), QJsonArray());
    WaSession *s = startSession(true);
    QVERIFY(s);
    QTRY_COMPARE(s->chats()->count(), 4);
    ListMirror mirror(s->chats(), ChatListModel::JidRole);

    // Новое сообщение в чате 3: наверх.
    push(testutil::chatEvent(Chat(jid(3), QStringLiteral("Чат 3"), kBase + 10).unread(1).preview(QStringLiteral("эй"))));
    QCOMPARE(s->chats()->jidAt(0), jid(3));
    QCOMPARE(mirror.stats().removes, 1);
    QCOMPARE(mirror.stats().inserts, 1);
    // Новый чат.
    push(testutil::chatEvent(Chat(jid(50), QStringLiteral("Новый"), kBase + 20)));
    QCOMPARE(s->chats()->jidAt(0), jid(50));
    // Пустой чат без сообщений - не показывается; пустая группа - да.
    push(testutil::chatEvent(Chat(jid(51), QStringLiteral("Пусто"), 0)));
    QVERIFY(!s->chats()->contains(jid(51)));
    push(testutil::chatEvent(Chat(QStringLiteral("120363@g.us"), QStringLiteral("Группа"), 0).group()));
    QVERIFY(s->chats()->contains(QStringLiteral("120363@g.us")));
    // Уже известный чат с ts 0 - обновляется.
    push(testutil::chatEvent(Chat(jid(1), QStringLiteral("Чат 1 (новое имя)"), 0)));
    QCOMPARE(s->chatTitle(jid(1)), QStringLiteral("Чат 1 (новое имя)"));
    // Без jid - мимо.
    push(testutil::chatEvent(Chat(QString(), QStringLiteral("x"), kBase)));
    QCOMPARE(s->chats()->count(), 6);
    // Удалён.
    push(QJsonObject(json::parseObject("{\"type\":\"chat_delete\",\"chat\":\"79000000002@s.whatsapp.net\"}")));
    QVERIFY(!s->chats()->contains(jid(2)));

    const QString problem = mirror.verify();
    QVERIFY2(problem.isEmpty(), qPrintable(problem));
    QCOMPARE(mirror.stats().bridgeResets(), 0);
}

void TestSession::archiveAndBack()
{
    answerChats(chats(0, 3), archive(10, 2));
    WaSession *s = startSession(true);
    QVERIFY(s);
    QTRY_COMPARE(s->archived()->count(), 2);
    push(testutil::chatEvent(Chat(jid(1), QStringLiteral("Чат 1"), kBase - 60).archived()));
    QVERIFY(!s->chats()->contains(jid(1)));
    QVERIFY(s->archived()->contains(jid(1)));
    QCOMPARE(s->archived()->jidAt(0), jid(1));          // свежее архивных
    QVERIFY(s->chatArchived(jid(1)));
    push(testutil::chatEvent(Chat(jid(11), QStringLiteral("Чат 11"), kBase - 11 * 60)));
    QVERIFY(s->chats()->contains(jid(11)));
    QVERIFY(!s->archived()->contains(jid(11)));
    QCOMPARE(s->chats()->jidAt(s->chats()->count() - 1), jid(11));
    push(QJsonObject(json::parseObject("{\"type\":\"chat_delete\",\"chat\":\"79000000010@s.whatsapp.net\"}")));
    QCOMPARE(s->archived()->count(), 1);
}

void TestSession::unreadMark()
{
    const qint64 later = QDateTime::currentMSecsSinceEpoch() + 3600 * 1000;
    QJsonArray list;
    list.append(Chat(jid(0), QStringLiteral("А"), kBase).unread(2).json());
    list.append(Chat(jid(1), QStringLiteral("Б"), kBase - 1).unread(1).json());
    list.append(Chat(jid(2), QStringLiteral("В"), kBase - 2).unread(5).mutedUntil(later).json());
    list.append(Chat(jid(3), QStringLiteral("Г"), kBase - 3).json());
    QJsonArray archived;
    archived.append(Chat(jid(4), QStringLiteral("Д"), kBase - 4).unread(9).archived().json());
    answerChats(list, archived);
    WaSession *s = startSession(true);
    QVERIFY(s);
    QTRY_COMPARE(s->unreadMark(), QStringLiteral("2"));   // архив и без звука - не в счёт

    // «прочитано» из меню - отметка пропадает сразу, не дожидаясь телефона.
    QSignalSpy mark(s, SIGNAL(unreadMarkChanged()));
    s->toggleRead(jid(0));
    QCOMPARE(s->unreadMark(), QStringLiteral("1"));
    QCOMPARE(mark.count(), 1);
    QVERIFY(!s->chatUnread(jid(0)));
    QTRY_COMPARE(fake::lastCall("wa_mark_read"), jid(0));

    // «непрочитано» - через ядро; отметка - с событием чата.
    s->toggleRead(jid(3));
    QTRY_COMPARE(fake::lastRequest("wa_modify_chat").value(QStringLiteral("markUnread")).toBool(), true);
    QCOMPARE(fake::lastRequest("wa_modify_chat").value(QStringLiteral("chat")).toString(), jid(3));
    QCOMPARE(s->unreadMark(), QStringLiteral("1"));
    push(testutil::chatEvent(Chat(jid(3), QStringLiteral("Г"), kBase - 3).unread(-1)));
    QCOMPARE(s->unreadMark(), QStringLiteral("2"));

    s->toggleRead(jid(1));
    s->toggleRead(jid(3));
    QCOMPARE(s->unreadMark(), QString());                 // никого - пусто, а не «0»
}

void TestSession::commands()
{
    const qint64 later = QDateTime::currentMSecsSinceEpoch() + 3600 * 1000;
    QJsonArray list;
    list.append(Chat(jid(0), QStringLiteral("А"), kBase).pinned().json());
    list.append(Chat(jid(1), QStringLiteral("Б"), kBase - 1).mutedUntil(later).json());
    list.append(Chat(jid(2), QStringLiteral("В"), kBase - 2).json());
    answerChats(list, QJsonArray());
    WaSession *s = startSession(true);
    QVERIFY(s);
    QTRY_COMPARE(s->chats()->count(), 3);

    s->pin(jid(0));
    QTRY_COMPARE(fake::count("wa_modify_chat"), 1);
    QCOMPARE(fake::lastCall("wa_modify_chat"), QStringLiteral("{\"chat\":\"%1\",\"pin\":false}").arg(jid(0)));
    s->pin(jid(2));
    QTRY_COMPARE(fake::count("wa_modify_chat"), 2);
    QCOMPARE(fake::lastCall("wa_modify_chat"), QStringLiteral("{\"chat\":\"%1\",\"pin\":true}").arg(jid(2)));
    s->archive(jid(2));
    QTRY_COMPARE(fake::count("wa_modify_chat"), 3);
    QCOMPARE(fake::lastCall("wa_modify_chat"), QStringLiteral("{\"archive\":true,\"chat\":\"%1\"}").arg(jid(2)));
    s->toggleMute(jid(1));                               // заглушён - включить звук
    QTRY_COMPARE(fake::count("wa_modify_chat"), 4);
    QCOMPARE(fake::lastCall("wa_modify_chat"), QStringLiteral("{\"chat\":\"%1\",\"muteUntilMs\":0}").arg(jid(1)));
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    s->toggleMute(jid(2));                               // без звука на 8 часов
    QTRY_COMPARE(fake::count("wa_modify_chat"), 5);
    const qint64 until = qint64(fake::lastRequest("wa_modify_chat").value(QStringLiteral("muteUntilMs")).toDouble());
    QVERIFY(qAbs(until - (now + 8LL * 3600 * 1000)) < 5000);
    QVERIFY(fake::lastCall("wa_modify_chat").contains(QString::number(until)));   // цифрами, не 1.7e+12
    s->deleteChat(jid(2));
    QTRY_COMPARE(fake::count("wa_modify_chat"), 6);
    QCOMPARE(fake::lastCall("wa_modify_chat"), QStringLiteral("{\"chat\":\"%1\",\"delete\":true}").arg(jid(2)));
    s->pin(QString());                                   // без jid - ничего
    QTest::qWait(50);
    QCOMPARE(fake::count("wa_modify_chat"), 6);

    s->refresh();
    QTRY_COMPARE(fake::count("wa_client_reconnect_now"), 1);
    QTRY_COMPARE(chatQueries(), 4);
    s->reconnectNow();
    QTRY_COMPARE(fake::count("wa_client_reconnect_now"), 2);
    s->logout();
    QTRY_COMPARE(fake::count("wa_client_logout"), 1);
}

void TestSession::commandFailures()
{
    answerChats(chats(0, 2), QJsonArray());
    WaSession *s = startSession(true);
    QVERIFY(s);
    QTRY_COMPARE(s->chats()->count(), 2);
    QSignalSpy failed(s, SIGNAL(failed(QString,QString)));
    fake::fail("wa_modify_chat", fake::key("pin", true), QStringLiteral("not connected"));
    fake::fail("wa_modify_chat", fake::key("archive", true), QString());
    fake::fail("wa_client_logout", QString(), QStringLiteral("timed out"));
    s->pin(jid(1));
    QTRY_COMPARE(failed.count(), 1);
    QCOMPARE(failed.at(0).at(0).toString(), QStringLiteral("Не вышло"));
    QCOMPARE(failed.at(0).at(1).toString(), QStringLiteral("not connected"));
    s->archive(jid(1));
    QTRY_COMPARE(failed.count(), 2);
    QCOMPARE(failed.at(1).at(0).toString(), QStringLiteral("Не вышло"));
    s->logout();
    QTRY_COMPARE(failed.count(), 3);
    QCOMPARE(failed.at(2).at(1).toString(), QStringLiteral("timed out"));
    QVERIFY(Log::recent().contains(QStringLiteral("[chat] ОШИБКА pin — not connected")));
}

void TestSession::search()
{
    answerChats(chats(0, 5), archive(10, 2));
    QJsonArray found;
    found.append(Chat(jid(3), QStringLiteral("Чат 3"), kBase - 180).json());
    answerChats(found, QJsonArray(), QStringLiteral("Ан"));
    WaSession *s = startSession(true);
    QVERIFY(s);
    QTRY_COMPARE(s->archived()->count(), 2);
    ListMirror mirror(s->chats(), ChatListModel::JidRole);
    QSignalSpy searchChanged(s, SIGNAL(searchChanged()));

    s->setSearch(QStringLiteral("  Ан "));               // ищется без пробелов по краям
    QCOMPARE(s->search(), QStringLiteral("  Ан "));       // хранится как введено
    QCOMPARE(searchChanged.count(), 1);
    QTRY_COMPARE(s->archived()->count(), 0);
    QCOMPARE(s->chats()->count(), 1);
    QCOMPARE(s->chats()->jidAt(0), jid(3));
    QCOMPARE(QStringList(fake::calls("wa_get_chats").mid(2)),
             QStringList() << chatsQuery(false, QStringLiteral("Ан")) << chatsQuery(true, QStringLiteral("Ан")));
    QVERIFY(!s->chatsHint());

    // Те же буквы с другими пробелами - не новый поиск.
    s->setSearch(QStringLiteral("Ан"));
    QTest::qWait(50);
    QCOMPARE(chatQueries(), 4);

    // Пока показана выборка, события "chat" её не правят.
    push(testutil::chatEvent(Chat(jid(0), QStringLiteral("Чат 0"), kBase + 100)));
    QCOMPARE(s->chats()->count(), 1);

    // Поиск на вкладке контактов - по контактам.
    QJsonArray people;
    QJsonObject anna;
    anna.insert(QStringLiteral("jid"), jid(3));
    anna.insert(QStringLiteral("title"), QStringLiteral("Анна"));
    people.append(anna);
    fake::answer("wa_get_contacts", QStringLiteral("Анн"), people);
    s->setTab(WaSession::ContactsTab);
    QTRY_COMPARE(fake::count("wa_get_contacts"), 1);
    s->setSearch(QStringLiteral("Анн"));
    QTRY_COMPARE(s->contacts()->count(), 1);
    QCOMPARE(fake::lastCall("wa_get_contacts"), QStringLiteral("Анн"));
    QCOMPARE(chatQueries(), 4);                          // чаты не трогали

    // Закрыть поиск: всё заново, и чаты, и контакты.
    s->closeSearch();
    QCOMPARE(s->search(), QString());
    QTRY_COMPARE(s->chats()->count(), 5);
    QTRY_COMPARE(s->archived()->count(), 2);
    QTRY_COMPARE(fake::lastCall("wa_get_contacts"), QString());
    QCOMPARE(s->chats()->jidAt(0), jid(0));
    const QString problem = mirror.verify();
    QVERIFY2(problem.isEmpty(), qPrintable(problem));
    QCOMPARE(mirror.stats().moves + mirror.stats().layouts + mirror.stats().bulk, 0);

    // Закрыть закрытый - ничего.
    const int before = chatQueries();
    s->closeSearch();
    QTest::qWait(50);
    QCOMPARE(chatQueries(), before);
}

void TestSession::staleSearchReplyDropped()
{
    // Набрали «Ан», потом «Анн» быстрее, чем ядро ответило: ответ на «Ан»
    // устарел и список не трогает.
    answerChats(chats(0, 3), QJsonArray());
    QJsonArray an;
    an.append(Chat(jid(1), QStringLiteral("Анна"), kBase).json());
    an.append(Chat(jid(2), QStringLiteral("Антон"), kBase - 1).json());
    QJsonArray ann;
    ann.append(Chat(jid(1), QStringLiteral("Анна"), kBase).json());
    answerChats(an, QJsonArray(), QStringLiteral("Ан"));
    answerChats(ann, QJsonArray(), QStringLiteral("Анн"));
    WaSession *s = startSession(true);
    QVERIFY(s);
    QTRY_COMPARE(s->chats()->count(), 3);
    QTRY_COMPARE(chatQueries(), 2);

    ::fake_hold("wa_get_chats", 1);
    s->setSearch(QStringLiteral("Ан"));
    s->setSearch(QStringLiteral("Анн"));
    QTRY_COMPARE(::fake_held_calls("wa_get_chats"), 1);
    ::fake_hold("wa_get_chats", 0);
    QTRY_COMPARE(chatQueries(), 5);                      // «Ан» (без архива), «Анн», архив «Анн»
    QTRY_COMPARE(s->chats()->count(), 1);
    QCOMPARE(s->chats()->jidAt(0), jid(1));
    QCOMPARE(fake::calls("wa_get_chats").at(2), chatsQuery(false, QStringLiteral("Ан")));
    QVERIFY(!fake::calls("wa_get_chats").contains(chatsQuery(true, QStringLiteral("Ан"))));
    // Ответ на «Ан» не разбирался вовсе: «Антон» из него так и не стал именем чата 2.
    QCOMPARE(text::Names::get(jid(2)), QStringLiteral("Чат 2"));
}

void TestSession::contactsTab()
{
    WaSession *s = startSession(true);
    QVERIFY(s);
    QVERIFY(!s->contactsHint());                         // ещё не читали
    s->setTab(WaSession::ContactsTab);
    QCOMPARE(s->tab(), int(WaSession::ContactsTab));
    QTRY_COMPARE(fake::count("wa_get_contacts"), 1);
    QTRY_VERIFY(s->contactsHint());                      // пусто - подсказка
    s->setTab(WaSession::ChatsTab);
    s->setTab(WaSession::ContactsTab);
    QTest::qWait(50);
    QCOMPARE(fake::count("wa_get_contacts"), 1);         // уже есть - не перечитывать

    // С историей приходят и контакты: при следующем открытии вкладки - заново.
    QJsonArray people;
    QJsonObject boris;
    boris.insert(QStringLiteral("jid"), jid(7));
    boris.insert(QStringLiteral("title"), QStringLiteral("Борис"));
    people.append(boris);
    fake::answer("wa_get_contacts", QString(), people);
    push(QJsonObject(json::parseObject("{\"type\":\"history\",\"messages\":1,\"chats\":1}")));
    s->setTab(WaSession::ArchiveTab);
    s->setTab(WaSession::ContactsTab);
    QTRY_COMPARE(s->contacts()->count(), 1);
    QVERIFY(!s->contactsHint());
    QCOMPARE(text::Names::get(jid(7)), QStringLiteral("Борис"));
}

void TestSession::typingPresence()
{
    QJsonArray list;
    list.append(Chat(jid(0), QStringLiteral("Анна"), kBase).preview(QStringLiteral("привет")).json());
    list.append(Chat(QStringLiteral("120363@g.us"), QStringLiteral("Семья"), kBase - 1).group()
                    .preview(QStringLiteral("ужин в 7")).sender(QStringLiteral("Иван")).json());
    answerChats(list, QJsonArray());
    WaSession *s = startSession(true);
    QVERIFY(s);
    QTRY_COMPARE(s->chats()->count(), 2);
    text::Names::remember(jid(5), QStringLiteral("Иван"));
    const int role = ChatListModel::PreviewTextRole;
    ChatListModel *m = s->chats();

    QJsonObject p = json::parseObject(QStringLiteral(
        "{\"type\":\"presence\",\"chat\":\"%1\",\"presences\":[{\"jid\":\"%1\",\"state\":\"composing\"}]}").arg(jid(0)).toUtf8());
    push(p);
    QCOMPARE(m->data(m->index(0), role).toString(), QStringLiteral("печатает…"));
    push(json::parseObject(QStringLiteral(
        "{\"type\":\"presence\",\"chat\":\"%1\",\"presences\":[{\"jid\":\"%1\",\"state\":\"recording\"}]}").arg(jid(0)).toUtf8()));
    QCOMPARE(m->data(m->index(0), role).toString(), QStringLiteral("записывает голосовое…"));

    push(json::parseObject(QStringLiteral(
        "{\"type\":\"presence\",\"chat\":\"120363@g.us\",\"presences\":[{\"jid\":\"%1\",\"state\":\"composing\"}]}").arg(jid(5)).toUtf8()));
    QCOMPARE(m->data(m->index(1), role).toString(), QStringLiteral("Иван печатает…"));
    push(json::parseObject(QStringLiteral(
        "{\"type\":\"presence\",\"chat\":\"120363@g.us\",\"presences\":[{\"jid\":\"%1\",\"state\":\"recording\"}]}").arg(jid(6)).toUtf8()));
    QCOMPARE(m->data(m->index(1), role).toString(), QStringLiteral("2 печатают…"));   // по участнику: оба
    push(json::parseObject(QStringLiteral(
        "{\"type\":\"presence\",\"chat\":\"120363@g.us\",\"presences\":[{\"jid\":\"%1\",\"state\":\"available\"}]}").arg(jid(5)).toUtf8()));
    QCOMPARE(m->data(m->index(1), role).toString(), QStringLiteral("+7 900 000-00-06 записывает…"));

    // Обновление строки (новое сообщение) не снимает «печатает…».
    push(testutil::chatEvent(Chat(jid(0), QStringLiteral("Анна"), kBase + 5).preview(QStringLiteral("ещё"))));
    QCOMPARE(m->data(m->index(0), role).toString(), QStringLiteral("записывает голосовое…"));

    // paused / available - убрать.
    push(json::parseObject(QStringLiteral(
        "{\"type\":\"presence\",\"chat\":\"%1\",\"presences\":[{\"jid\":\"%1\",\"state\":\"paused\"}]}").arg(jid(0)).toUtf8()));
    QCOMPARE(m->data(m->index(0), role).toString(), QStringLiteral("ещё"));
    // Неизвестный чат - ничего.
    push(json::parseObject(QByteArray("{\"type\":\"presence\",\"chat\":\"1@s.whatsapp.net\",\"presences\":[{\"jid\":\"1@s.whatsapp.net\",\"state\":\"composing\"}]}")));
    QCOMPARE(m->count(), 2);
}

void TestSession::pairingCode()
{
    WaSession *s = startSession(false);
    QVERIFY(s);
    QSignalSpy can(s, SIGNAL(canRequestCodeChanged()));
    s->setPairingPhone(QStringLiteral("+7 (900) 12"));
    s->requestCode();
    QCOMPARE(s->loginStatus(), QStringLiteral("Номер целиком, с кодом страны."));
    QCOMPARE(fake::count("wa_request_pairing_code"), 0);

    fake::answer("wa_request_pairing_code", QString(), QByteArray("ABCD1234"));
    s->setPairingPhone(QStringLiteral("+7 (900) 123-45-67"));
    s->requestCode();
    QVERIFY(!s->canRequestCode());                       // пока ждём - кнопка выключена
    s->requestCode();                                    // второй раз - ничего
    QTRY_COMPARE(s->pairingCode(), QStringLiteral("ABCD-1234"));
    QVERIFY(s->canRequestCode());
    QCOMPARE(s->loginStatus(), QStringLiteral("Введите этот код на телефоне."));
    QCOMPARE(fake::calls("wa_request_pairing_code"), QStringList() << QStringLiteral("79001234567"));
    QVERIFY(can.count() >= 2);

    // Короткий номер стирает показанный код.
    s->setPairingPhone(QStringLiteral("123"));
    s->requestCode();
    QCOMPARE(s->pairingCode(), QString());

    fake::fail("wa_request_pairing_code", QString(), QStringLiteral("rate-overlimit"));
    s->setPairingPhone(QStringLiteral("79001234567"));
    s->requestCode();
    QTRY_COMPARE(s->loginStatus(), QStringLiteral("Код не получить: rate-overlimit"));
    QVERIFY(s->canRequestCode());

    fake::answer("wa_request_pairing_code", QString(), QByteArray("XYZ"));
    s->requestCode();
    QTRY_COMPARE(s->pairingCode(), QStringLiteral("XYZ"));   // не 8 знаков - как есть
}

void TestSession::meAndVersions()
{
    WaSession *s = startSession(true);
    QVERIFY(s);
    QCOMPARE(s->versionText(), QStringLiteral("версия 0.2.0"));
    QCOMPARE(s->appVersion(), QStringLiteral("0.2.0.7"));
    QCOMPARE(s->coreVersion(), QStringLiteral("WaCore 0.0.0 (fake)"));
    QSignalSpy me(s, SIGNAL(meChanged()));
    // Кириллица в JSON - через QStringLiteral: узкий литерал VS2013 пишет в cp1251, а не в UTF-8.
    push(json::parseObject(QStringLiteral("{\"type\":\"me\",\"me\":{\"jid\":\"79000000000@s.whatsapp.net\",\"lid\":\"77@lid\",\"name\":\"Илья\"}}").toUtf8()));
    QCOMPARE(me.count(), 1);
    QCOMPARE(s->meName(), QStringLiteral("Илья"));
    QCOMPARE(s->mePhone(), QStringLiteral("+7 900 000-00-00"));
    QCOMPARE(text::Names::get(QStringLiteral("77@lid")), QStringLiteral("Вы"));
}

void TestSession::avatarEvent()
{
    answerChats(chats(0, 2), QJsonArray());
    fake::answer("wa_profile_picture", jid(1), QByteArray("C:\\wa\\avatars\\1.jpg"));
    WaSession *s = startSession(true);
    QVERIFY(s);
    QTRY_COMPARE(s->chats()->count(), 2);
    ChatListModel *m = s->chats();
    m->data(m->index(1), ChatListModel::AvatarRole);    // строку показали - запрос
    QTRY_COMPARE(m->data(m->index(1), ChatListModel::AvatarRole).toString(), QStringLiteral("C:\\wa\\avatars\\1.jpg"));
    QSignalSpy forgotten(s->avatars(), SIGNAL(forgotten(QString)));
    push(json::parseObject(QStringLiteral("{\"type\":\"avatar\",\"jid\":\"%1\"}").arg(jid(1)).toUtf8()));
    QCOMPARE(forgotten.count(), 1);
    QCOMPARE(m->data(m->index(1), ChatListModel::AvatarRole).toString(), QString());   // спросится заново
    QTRY_COMPARE(m->data(m->index(1), ChatListModel::AvatarRole).toString(), QStringLiteral("C:\\wa\\avatars\\1.jpg"));
    QCOMPARE(fake::count("wa_profile_picture") >= 2, true);
}

void TestSession::bridgeRulesThroughout()
{
    // Жизнь списка от первого заполнения до поиска и обратно - глазами XAML.
    answerChats(chats(0, 40), QJsonArray());
    WaSession *s = startSession(true);
    QVERIFY(s);
    ListMirror mirror(s->chats(), ChatListModel::JidRole);
    QTRY_COMPARE(s->chats()->count(), 40);
    QCOMPARE(mirror.stats().resets, 1);                  // первое заполнение
    mirror.clearStats();

    // Пачка событий: десяток чатов с новыми сообщениями.
    ::fake_hold_events(1);
    for (int i = 0; i < 10; ++i)
        fake::push(testutil::chatEvent(Chat(jid(30 + i), QStringLiteral("Чат %1").arg(30 + i), kBase + 100 + i).unread(1)));
    ::fake_hold_events(0);
    QTRY_COMPARE(s->chats()->jidAt(0), jid(39));
    QTRY_COMPARE(s->unreadMark(), QStringLiteral("10"));
    QCOMPARE(mirror.stats().bridgeResets(), 0);
    QVERIFY(mirror.stats().maxBlock < int(ListMirror::kBulkChangeThreshold));

    // Перечитывание после истории - то же, что уже показано, плюс два новых.
    QJsonArray fresh;
    for (int i = 39; i >= 30; --i)
        fresh.append(Chat(jid(i), QStringLiteral("Чат %1").arg(i), kBase + 100 + (i - 30)).unread(1).json());
    fresh.append(Chat(jid(90), QStringLiteral("Новый 1"), kBase + 50).json());
    fresh.append(Chat(jid(91), QStringLiteral("Новый 2"), kBase + 40).json());
    const QJsonArray older = chats(0, 30);
    for (int i = 0; i < older.size(); ++i)
        fresh.append(older.at(i));
    answerChats(fresh, QJsonArray());
    mirror.clearStats();
    const QHash<QString, int> before = mirror.serials();
    push(json::parseObject("{\"type\":\"history\",\"messages\":2,\"chats\":2}"));
    QTRY_COMPARE(s->chats()->count(), 42);
    QCOMPARE(mirror.stats().bridgeResets(), 0);
    QCOMPARE(mirror.reinsertedSince(before), QStringList());   // старые строки не мигнули
    QCOMPARE(mirror.stats().inserts, 2);

    // «Печатает…» и отметка прочитанного - только dataChanged.
    push(json::parseObject(QStringLiteral(
        "{\"type\":\"presence\",\"chat\":\"%1\",\"presences\":[{\"jid\":\"%1\",\"state\":\"composing\"}]}").arg(jid(5)).toUtf8()));
    s->toggleRead(jid(39));
    QCOMPARE(s->unreadMark(), QStringLiteral("9"));

    // Поиск и его закрытие - выборка и обратно; без перемещений.
    QJsonArray found;
    found.append(Chat(jid(5), QStringLiteral("Чат 5"), kBase - 300).json());
    answerChats(found, QJsonArray(), QStringLiteral("5"));
    s->setSearch(QStringLiteral("5"));
    QTRY_COMPARE(s->chats()->count(), 1);
    s->closeSearch();
    QTRY_COMPARE(s->chats()->count(), 42);

    const QString problem = mirror.verify();
    QVERIFY2(problem.isEmpty(), qPrintable(problem));
    QCOMPARE(mirror.stats().moves, 0);
    QCOMPARE(mirror.stats().layouts, 0);
    QCOMPARE(mirror.stats().bulk, 0);
    QVERIFY(mirror.stats().maxBlock < int(ListMirror::kBulkChangeThreshold));
}

// ----- соединение: привязка, сеть, «впереди» -----

void TestSession::pairingCodeGuards()
{
    WaSession *s = startSession(false);
    QVERIFY(s);
    QVERIFY(s->canRequestCode());
    // Семь цифр - тоже номер (Sup: от 7).
    fake::answer("wa_request_pairing_code", QString(), QByteArray("ABCD1234"));
    s->setPairingPhone(QStringLiteral("+1 234-5678"));
    s->requestCode();
    QTRY_COMPARE(s->pairingCode(), QStringLiteral("ABCD-1234"));
    QCOMPARE(fake::lastCall("wa_request_pairing_code"), QStringLiteral("12345678"));
    s->setPairingPhone(QStringLiteral("1234567"));
    s->requestCode();
    QTRY_COMPARE(fake::count("wa_request_pairing_code"), 2);
    QTRY_VERIFY(s->canRequestCode());

    // Соединение сменилось - код того соединения больше не годится.
    QSignalSpy codeChanged(s, SIGNAL(pairingCodeChanged()));
    pushState(QStringLiteral("connecting"));
    QCOMPARE(s->pairingCode(), QString());
    QCOMPARE(codeChanged.count(), 1);
    pushState(QStringLiteral("waiting"));
    QCOMPARE(codeChanged.count(), 1);                     // уже пусто - без сигнала

    // Вошли - код больше не просят (BaileysCPP переписал бы им свой номер).
    QSignalSpy can(s, SIGNAL(canRequestCodeChanged()));
    push(testutil::event(QStringLiteral("paired")));
    pushState(QStringLiteral("open"));
    QVERIFY(can.count() >= 1);
    QVERIFY(!s->canRequestCode());
    pushState(QStringLiteral("waiting"));
    QVERIFY(!s->canRequestCode());                        // привязано - и без связи
}

void TestSession::networkUpAndReconnect()
{
    WaSession *s = startSession(true);
    QVERIFY(s);
    pushState(QStringLiteral("closed"), 440);
    // Сеть вернулась, пробуждение: ядру - «сеть есть», не «подключись»: после
    // 440 это выбило бы другое устройство.
    s->networkUp();
    QTRY_COMPARE(fake::count("wa_client_network_up"), 1);
    QCOMPARE(fake::count("wa_client_reconnect_now"), 0);
    // Нажатие на плашку - просьба человека.
    s->reconnectNow();
    QTRY_COMPARE(fake::count("wa_client_reconnect_now"), 1);
}

void TestSession::foregroundReachesCore()
{
    WaSession *s = startSession(true);
    QVERIFY(s);
    // При запуске - сразу: первое соединение уже знает, «в сети» ли мы.
    QCOMPARE(fake::lastCall("wa_client_set_foreground"), QStringLiteral("1\t1"));
    QVERIFY(s->foreground());
    QSignalSpy fg(s, SIGNAL(foregroundChanged(bool)));

    s->setVisible(false);                                 // свернули
    QCOMPARE(fake::lastCall("wa_client_set_foreground"), QStringLiteral("0\t1"));
    QCOMPARE(fg.count(), 1);
    QCOMPARE(fg.at(0).at(0).toBool(), false);
    s->setActive(false);                                  // ничего не изменилось - ни вызова, ни сигнала
    QCOMPARE(fake::count("wa_client_set_foreground"), 2);
    QCOMPARE(fg.count(), 1);
    s->setVisible(true);                                  // видно, но не активно (позади других окон)
    QVERIFY(!s->foreground());
    QCOMPARE(fake::count("wa_client_set_foreground"), 2);
    s->setActive(true);
    QVERIFY(s->foreground());
    QCOMPARE(fake::lastCall("wa_client_set_foreground"), QStringLiteral("1\t1"));
    QCOMPARE(fg.count(), 2);

    // Настройка «показывать в сети» - ядру сразу, а не со следующего запуска.
    SettingsView *view = s->createSettingsView();
    view->setShowOnline(false);
    QCOMPARE(fake::lastCall("wa_client_set_foreground"), QStringLiteral("1\t0"));
    s->setVisible(false);
    QCOMPARE(fake::lastCall("wa_client_set_foreground"), QStringLiteral("0\t0"));
    delete view;
}

void TestSession::loginShownRetriesExpiredCodes()
{
    WaSession *s = startSession(false);
    QVERIFY(s);
    pushState(QStringLiteral("closed"), 408, QStringLiteral("QR code expired"));
    s->loginShown();                                      // страница входа снова на экране - новые коды
    QTRY_COMPARE(fake::count("wa_client_reconnect_now"), 1);
    pushState(QStringLiteral("connecting"));
    s->loginShown();                                      // и так соединяется - ничего
    QTest::qWait(30);
    QCOMPARE(fake::count("wa_client_reconnect_now"), 1);
}

// ----- ui1 -----

void TestSession::storageBanner()
{
    // Событие storage ядра: full / corrupt - плашка, "" - прочь.
    WaSession *s = startSession(true);
    QVERIFY(s);
    QSignalSpy changed(s, SIGNAL(storageChanged()));
    QCOMPARE(s->storageText(), QString());
    QJsonObject e = testutil::event(QStringLiteral("storage"));
    e.insert(QStringLiteral("error"), QStringLiteral("full"));
    push(e);
    QCOMPARE(s->storageText(),
             QStringLiteral("Память телефона заполнена: новые сообщения сохранятся, когда освободится место"));
    push(e);                                            // то же - без сигнала
    QCOMPARE(changed.count(), 1);
    e.insert(QStringLiteral("error"), QStringLiteral("corrupt"));
    push(e);
    QVERIFY(s->storageText().startsWith(QStringLiteral("Хранилище переписки повреждено")));
    e.insert(QStringLiteral("error"), QString());
    push(e);
    QCOMPARE(s->storageText(), QString());
    QCOMPARE(changed.count(), 3);
}

void TestSession::searchMessagesLink()
{
    WaSession *s = startSession(true);
    QVERIFY(s);
    QCOMPARE(s->searchMessagesText(), QStringLiteral("искать в сообщениях"));
    QSignalSpy changed(s, SIGNAL(searchChanged()));
    s->setSearch(QStringLiteral("  встреча "));
    QVERIFY(changed.count() >= 1);
    QCOMPARE(s->searchMessagesText(), QStringLiteral("найти «встреча» в сообщениях"));
}

void TestSession::searchHistory()
{
    // Sup SearchModel::remember: сжатый, без повторов, новые первыми, десять,
    // пустое - мимо; переживает перезапуск (settings.ini), уходит с отвязкой.
    WaSession *s = startSession(true);
    QVERIFY(s);
    QSignalSpy changed(s, SIGNAL(searchHistoryChanged()));
    s->rememberSearch(QStringLiteral("   "));
    QCOMPARE(changed.count(), 0);
    QCOMPARE(s->searchHistory(), QStringList());
    s->rememberSearch(QStringLiteral("  Встреча   завтра "));
    s->rememberSearch(QStringLiteral("отчёт"));
    s->rememberSearch(QStringLiteral("встреча завтра"));         // другой регистр - другой запрос
    s->rememberSearch(QStringLiteral("Встреча завтра"));         // повтор - наверх
    QCOMPARE(s->searchHistory(), QStringList() << QStringLiteral("Встреча завтра") << QStringLiteral("встреча завтра")
                                               << QStringLiteral("отчёт"));
    for (int i = 0; i < 12; ++i)
        s->rememberSearch(QStringLiteral("запрос %1").arg(i));
    QCOMPARE(s->searchHistory().size(), int(WaSession::kSearchHistory));
    QCOMPARE(s->searchHistory().first(), QStringLiteral("запрос 11"));
    QCOMPARE(s->searchHistory().last(), QStringLiteral("запрос 2"));

    // Перезапуск: то же.
    session_.reset();
    s = startSession(true);
    QVERIFY(s);
    QCOMPARE(s->searchHistory().first(), QStringLiteral("запрос 11"));

    // Отвязка: что искали в старой учётной записи - прочь.
    pushState(QStringLiteral("logged_out"), 401, QStringLiteral("logged out on the phone"));
    QCOMPARE(s->searchHistory(), QStringList());
}

QTEST_GUILESS_MAIN(TestSession)
#include "tst_session.moc"
