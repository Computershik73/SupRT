// Присутствие и «прочитано» открытого чата (client/chatsession) и «печатает…»
// в списке (client/session) против поддельного ядра.
//
// Sup (ConversationPage.qml, chat/messenger.cpp):
//   - подписка на присутствие живёт одно соединение: после каждого открытия
//     соединения - снова, и для группы; чат, открытый без связи, - когда связь
//     будет; при разрыве «в сети» и «печатает…» из шапки уходят;
//   - «печатает…» без «паузы» гаснет через 25 с (у собеседника - «в сети»);
//     в группе - по участнику: «пауза» или «в сети» одного не гасит другого;
//     сообщение гасит «печатает…» своего автора;
//   - «прочитано» - только пока чат перед глазами: окно видно и активно;
//     пришедшее без нас - когда окно вернут; прочитано - уведомление чата прочь.
// Сроки в тестах короче (setTypingTimeout), секунда «прочитано» - настоящая.
// ui2: шапка группы - «N участников, M в сети» (presence ядра с online); без
// связи - снова только участники; «печатает…» главнее.
// ui3 (Sup ConversationPage subtitle, 0.0.25/0.0.26): у человека, от которого
// ещё ничего не слышно или чьё время скрыто, - «не в сети», а не номер (у LID -
// не пусто); пришедшее время помнится, пока чат открыт (Sup: lastSeen > 0).

#include <QtTest/QtTest>

#include <QtCore/QDir>
#include <QtCore/QPointer>
#include <QtCore/QTemporaryDir>

#include "chatsession.h"
#include "json/jsonread.h"
#include "log/log.h"
#include "session.h"
#include "support/fake.h"
#include "support/testutil.h"
#include "text/formats.h"
#include "text/names.h"
#include "wa/coreapi.h"
#include "wa/waclient.h"

using namespace wa;
using testutil::Chat;

class TestPresence : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();
    void cleanup();

    void subscribedAgainAfterReconnect();
    void openedOfflineSubscribesWhenOpen();
    void groupIsSubscribedToo();
    void typingTimesOut();
    void typingEndsWithTheMessage();
    void groupTypingPerParticipant();
    void groupOnlineCount();
    void personOfflineSubtitle();
    void markReadOnlyOnScreen();
    void markReadWaitsForActivation();
    void markReadClearsNotification();
    void listTypingTimesOut();
    void listTypingPerParticipant();
    void listTypingEndsWithMessageAndDisconnect();

private:
    void startSession();
    ChatSession *openChat(const QString &jid);
    void push(const QJsonObject &event);
    void pushState(const QString &state);
    void presence(const QString &chat, const QString &who, const QString &state, qint64 lastSeen = 0);
    void message(const QString &chat, const QString &id, const QString &sender);

    QScopedPointer<QTemporaryDir> dir_;
    QScopedPointer<WaSession> session_;
    QPointer<ChatSession> chat_;
};

namespace {

const qint64 kBase = 1727280000;
const int kTypingMs = 300;

QString jid(int i)
{
    return QStringLiteral("7900%1@s.whatsapp.net").arg(i, 7, 10, QLatin1Char('0'));
}

QString group()
{
    return QStringLiteral("120363@g.us");
}

QString chatsQuery(bool archived)
{
    return QStringLiteral("{\"archived\":%1,\"limit\":500,\"search\":\"\"}")
        .arg(archived ? QStringLiteral("true") : QStringLiteral("false"));
}

int subscriptions(const QString &jid)
{
    return fake::calls("wa_subscribe_presence").count(jid);
}

} // namespace

void TestPresence::initTestCase()
{
    qRegisterMetaType<QVector<int> >("QVector<int>");
    QString error;
    QVERIFY2(loadCore(&error), qPrintable(error));
}

void TestPresence::init()
{
    fake::reset();
    dir_.reset(new QTemporaryDir);
    QVERIFY(dir_->isValid());
    Log::open(dir_->path(), QStringLiteral("0.2.0.7"));
    text::Names::remember(jid(5), QStringLiteral("Иван"));
    text::Names::remember(jid(6), QStringLiteral("Пётр"));
}

void TestPresence::cleanup()
{
    delete chat_.data();
    session_.reset();
    Log::flush();
}

void TestPresence::startSession()
{
    QJsonArray list;
    list.append(Chat(jid(1), QStringLiteral("Анна"), kBase).preview(QStringLiteral("привет")).json());
    list.append(Chat(group(), QStringLiteral("Семья"), kBase - 1).group().preview(QStringLiteral("ужин в 7")).json());
    fake::answer("wa_get_chats", chatsQuery(false), list);
    fake::answer("wa_get_chats", chatsQuery(true), QJsonArray());
    ::fake_set_registered(1);
    session_.reset(new WaSession);
    session_->setLocalFolder(QDir::toNativeSeparators(dir_->path()));
    session_->setAppVersion(QStringLiteral("0.2.0.7"));
    QVERIFY(session_->start());
    QTRY_COMPARE(session_->chats()->count(), 2);
}

ChatSession *TestPresence::openChat(const QString &jid)
{
    chat_ = session_->openChat(jid);
    chat_->setTypingTimeout(kTypingMs);
    chat_->open();
    return chat_.data();
}

void TestPresence::push(const QJsonObject &event)
{
    QSignalSpy batch(session_->client(), SIGNAL(batchDone()));
    fake::push(event);
    QTRY_VERIFY(batch.count() >= 1);
}

void TestPresence::pushState(const QString &state)
{
    push(testutil::stateEvent(state, 0, QString()));
}

void TestPresence::presence(const QString &chat, const QString &who, const QString &state, qint64 lastSeen)
{
    QJsonObject p;
    p.insert(QStringLiteral("jid"), who);
    p.insert(QStringLiteral("state"), state);
    if (lastSeen > 0)
        p.insert(QStringLiteral("lastSeen"), double(lastSeen));
    QJsonObject e = testutil::event(QStringLiteral("presence"));
    e.insert(QStringLiteral("chat"), chat);
    e.insert(QStringLiteral("presences"), QJsonArray() << p);
    push(e);
}

void TestPresence::message(const QString &chat, const QString &id, const QString &sender)
{
    QJsonObject m;
    m.insert(QStringLiteral("chat"), chat);
    m.insert(QStringLiteral("id"), id);
    m.insert(QStringLiteral("kind"), QStringLiteral("text"));
    m.insert(QStringLiteral("text"), QStringLiteral("текст"));
    m.insert(QStringLiteral("ts"), double(kBase + 10));
    if (!sender.isEmpty())
        m.insert(QStringLiteral("sender"), sender);
    QJsonObject e = testutil::event(QStringLiteral("message"));
    e.insert(QStringLiteral("chat"), chat);
    e.insert(QStringLiteral("message"), m);
    push(e);
}

// ----- подписка -----

void TestPresence::subscribedAgainAfterReconnect()
{
    startSession();
    pushState(QStringLiteral("open"));
    ChatSession *c = openChat(jid(1));
    QTRY_COMPARE(subscriptions(jid(1)), 1);
    presence(jid(1), jid(1), QStringLiteral("available"));
    QCOMPARE(c->subtitle(), QStringLiteral("в сети"));

    // Разрыв: подписки больше нет, и старое «в сети» не возвращается.
    pushState(QStringLiteral("waiting"));
    QCOMPARE(c->subtitle(), QStringLiteral("нет соединения"));
    pushState(QStringLiteral("connecting"));
    pushState(QStringLiteral("open"));
    QCOMPARE(c->subtitle(), QStringLiteral("не в сети"));    // ui3: не номер
    QTRY_COMPARE(subscriptions(jid(1)), 2);              // подписались снова
    pushState(QStringLiteral("open"));                    // повтор того же - без новой подписки
    QTest::qWait(50);
    QCOMPARE(subscriptions(jid(1)), 2);
}

void TestPresence::openedOfflineSubscribesWhenOpen()
{
    startSession();
    pushState(QStringLiteral("connecting"));
    openChat(jid(1));
    QTest::qWait(50);
    QCOMPARE(subscriptions(jid(1)), 0);                   // не на чем
    pushState(QStringLiteral("open"));
    QTRY_COMPARE(subscriptions(jid(1)), 1);
}

void TestPresence::groupIsSubscribedToo()
{
    startSession();
    pushState(QStringLiteral("open"));
    openChat(group());
    QTRY_COMPARE(subscriptions(group()), 1);
    pushState(QStringLiteral("waiting"));
    pushState(QStringLiteral("open"));
    QTRY_COMPARE(subscriptions(group()), 2);
    QTRY_COMPARE(fake::count("wa_get_group"), 2);         // состав - заодно
}

// ----- «печатает…» в шапке -----

void TestPresence::typingTimesOut()
{
    startSession();
    pushState(QStringLiteral("open"));
    ChatSession *c = openChat(jid(1));
    presence(jid(1), jid(1), QStringLiteral("composing"));
    QCOMPARE(c->subtitle(), QStringLiteral("печатает…"));
    // «Пауза» не пришла: через срок - снова «в сети» (Sup).
    QTRY_COMPARE(c->subtitle(), QStringLiteral("в сети"));
    presence(jid(1), jid(1), QStringLiteral("recording"));
    QCOMPARE(c->subtitle(), QStringLiteral("записывает голосовое…"));
    // Каждое «печатает…» заводит срок заново.
    QTest::qWait(kTypingMs / 2);
    presence(jid(1), jid(1), QStringLiteral("composing"));
    QTest::qWait(kTypingMs / 2);
    QCOMPARE(c->subtitle(), QStringLiteral("печатает…"));
    QTRY_COMPARE(c->subtitle(), QStringLiteral("в сети"));
    // «Пауза» - «в сети» сразу (BaileysCPP шлёт её как available).
    presence(jid(1), jid(1), QStringLiteral("composing"));
    presence(jid(1), jid(1), QStringLiteral("paused"));
    QCOMPARE(c->subtitle(), QStringLiteral("в сети"));
}

void TestPresence::typingEndsWithTheMessage()
{
    startSession();
    pushState(QStringLiteral("open"));
    ChatSession *c = openChat(jid(1));
    c->setTypingTimeout(60000);
    presence(jid(1), jid(1), QStringLiteral("composing"));
    QCOMPARE(c->subtitle(), QStringLiteral("печатает…"));
    message(jid(1), QStringLiteral("m1"), QString());
    QCOMPARE(c->subtitle(), QStringLiteral("в сети"));    // написал - уже не печатает
}

void TestPresence::groupTypingPerParticipant()
{
    startSession();
    pushState(QStringLiteral("open"));
    ChatSession *c = openChat(group());
    c->setTypingTimeout(60000);
    presence(group(), jid(5), QStringLiteral("composing"));
    QCOMPARE(c->subtitle(), QStringLiteral("Иван печатает…"));
    // Другой участник «в сети» или «на паузе» - Иван всё ещё печатает.
    presence(group(), jid(6), QStringLiteral("available"));
    QCOMPARE(c->subtitle(), QStringLiteral("Иван печатает…"));
    presence(group(), jid(6), QStringLiteral("recording"));
    QCOMPARE(c->subtitle(), QStringLiteral("2 печатают…"));
    presence(group(), jid(5), QStringLiteral("paused"));
    QCOMPARE(c->subtitle(), QStringLiteral("Пётр записывает голосовое…"));
    // Сообщение Петра - Пётр уже не печатает.
    message(group(), QStringLiteral("g1"), jid(6));
    QCOMPARE(c->subtitle(), QStringLiteral("группа"));
    // Срок - и для группы.
    c->setTypingTimeout(kTypingMs);
    presence(group(), jid(5), QStringLiteral("composing"));
    QCOMPARE(c->subtitle(), QStringLiteral("Иван печатает…"));
    QTRY_COMPARE(c->subtitle(), QStringLiteral("группа"));
}

void TestPresence::groupOnlineCount()
{
    startSession();
    QJsonObject g;
    QJsonArray ps;
    for (int i = 1; i <= 12; ++i) {
        QJsonObject p;
        p.insert(QStringLiteral("jid"), jid(10 + i));
        ps << p;
    }
    g.insert(QStringLiteral("participants"), ps);
    fake::answer("wa_get_group", QString(), g);
    pushState(QStringLiteral("open"));
    ChatSession *c = openChat(group());
    c->setTypingTimeout(60000);
    QTRY_COMPARE(c->subtitle(), QStringLiteral("12 участников"));
    // Ядро: presence группы с числом в сети.
    auto online = [this](const QString &chat, int n) {
        QJsonObject e = testutil::event(QStringLiteral("presence"));
        e.insert(QStringLiteral("chat"), chat);
        e.insert(QStringLiteral("online"), n);
        QJsonObject p;
        p.insert(QStringLiteral("jid"), jid(11));
        p.insert(QStringLiteral("state"), QStringLiteral("available"));
        p.insert(QStringLiteral("online"), n);
        e.insert(QStringLiteral("presences"), QJsonArray() << p);
        push(e);
    };
    online(group(), 3);
    QCOMPARE(c->subtitle(), QStringLiteral("12 участников, 3 в сети"));
    QCOMPARE(c->onlineCount(), 3);
    // Чужая группа - мимо.
    online(QStringLiteral("120364@g.us"), 7);
    QCOMPARE(c->subtitle(), QStringLiteral("12 участников, 3 в сети"));
    // «печатает…» главнее; кончилось - снова число.
    presence(group(), jid(5), QStringLiteral("composing"));
    QCOMPARE(c->subtitle(), QStringLiteral("Иван печатает…"));
    presence(group(), jid(5), QStringLiteral("paused"));
    QCOMPARE(c->subtitle(), QStringLiteral("12 участников, 3 в сети"));
    // Никого - только участники.
    online(group(), 0);
    QCOMPARE(c->subtitle(), QStringLiteral("12 участников"));
    online(group(), 2);
    QCOMPARE(c->subtitle(), QStringLiteral("12 участников, 2 в сети"));
    // Разрыв: «в сети» больше не знаем.
    pushState(QStringLiteral("waiting"));
    QCOMPARE(c->subtitle(), QStringLiteral("нет соединения"));
    pushState(QStringLiteral("open"));
    QCOMPARE(c->subtitle(), QStringLiteral("12 участников"));
    QCOMPARE(c->onlineCount(), 0);

    // Чат с человеком числа не показывает.
    delete chat_.data();
    ChatSession *person = openChat(jid(1));
    online(jid(1), 1);
    QCOMPARE(person->onlineCount(), 0);
}

void TestPresence::personOfflineSubtitle()
{
    startSession();
    pushState(QStringLiteral("open"));
    ChatSession *c = openChat(jid(1));
    c->setTypingTimeout(60000);
    // Ещё ничего не слышно - «не в сети», а не номер.
    QCOMPARE(c->subtitle(), QStringLiteral("не в сети"));
    // Время скрыто: «не в сети» без времени.
    presence(jid(1), jid(1), QStringLiteral("unavailable"));
    QCOMPARE(c->subtitle(), QStringLiteral("не в сети"));
    // «в сети», «печатает…», «был(а) …» - как были.
    presence(jid(1), jid(1), QStringLiteral("available"));
    QCOMPARE(c->subtitle(), QStringLiteral("в сети"));
    const qint64 seen = QDateTime::currentMSecsSinceEpoch() / 1000 - 3600;
    presence(jid(1), jid(1), QStringLiteral("unavailable"), seen);
    QCOMPARE(c->subtitle(), text::lastSeen(seen));
    QVERIFY(c->subtitle().startsWith(QStringLiteral("был(а) ")));
    presence(jid(1), jid(1), QStringLiteral("composing"));
    QCOMPARE(c->subtitle(), QStringLiteral("печатает…"));
    // Потом время скрыли - прежнее помнится (Sup: lastSeen > 0).
    presence(jid(1), jid(1), QStringLiteral("unavailable"));
    QCOMPARE(c->subtitle(), text::lastSeen(seen));
    // Время чужого чата - мимо.
    presence(jid(2), jid(2), QStringLiteral("unavailable"), seen - 7200);
    QCOMPARE(c->subtitle(), text::lastSeen(seen));
    // Разрыв: «нет соединения»; связь снова, сервер ещё не ответил - то же время.
    pushState(QStringLiteral("waiting"));
    QCOMPARE(c->subtitle(), QStringLiteral("нет соединения"));
    pushState(QStringLiteral("open"));
    QCOMPARE(c->subtitle(), text::lastSeen(seen));

    // Чат LID: номера нет - и не пусто, а «не в сети»; время - своё.
    delete chat_.data();
    const QString lid = QStringLiteral("5550001@lid");
    ChatSession *hidden = openChat(lid);
    hidden->setTypingTimeout(60000);
    QCOMPARE(hidden->subtitle(), QStringLiteral("не в сети"));
    presence(lid, lid, QStringLiteral("available"));
    QCOMPARE(hidden->subtitle(), QStringLiteral("в сети"));
    presence(lid, lid, QStringLiteral("unavailable"));
    QCOMPARE(hidden->subtitle(), QStringLiteral("не в сети"));

    // Группа - как была: участники, без «не в сети».
    delete chat_.data();
    ChatSession *g = openChat(group());
    QCOMPARE(g->subtitle(), QStringLiteral("группа"));
    presence(group(), jid(5), QStringLiteral("unavailable"), seen);
    QCOMPARE(g->subtitle(), QStringLiteral("группа"));
}

// ----- «прочитано» -----

void TestPresence::markReadOnlyOnScreen()
{
    startSession();
    pushState(QStringLiteral("open"));
    session_->setVisible(false);                          // свёрнуто
    openChat(jid(1));
    message(jid(1), QStringLiteral("m1"), QString());
    QTest::qWait(int(ChatSession::kMarkReadMs) + 400);
    QCOMPARE(fake::count("wa_mark_read"), 0);             // никто не читал - синих галочек нет
    session_->setVisible(true);
    QTRY_COMPARE(fake::count("wa_mark_read"), 1);         // вернули окно - прочитано
    QCOMPARE(fake::lastCall("wa_mark_read"), jid(1));
    QTest::qWait(int(ChatSession::kMarkReadMs) + 200);
    QCOMPARE(fake::count("wa_mark_read"), 1);             // один раз
}

void TestPresence::markReadWaitsForActivation()
{
    // На столе: окно видно, но позади других (Sup: platformWindow.active).
    startSession();
    pushState(QStringLiteral("open"));
    openChat(jid(1));
    QTRY_COMPARE(fake::count("wa_mark_read"), 1);         // при открытии - перед глазами
    session_->setActive(false);
    message(jid(1), QStringLiteral("m1"), QString());
    QTest::qWait(int(ChatSession::kMarkReadMs) + 400);
    QCOMPARE(fake::count("wa_mark_read"), 1);
    session_->setActive(true);
    QTRY_COMPARE(fake::count("wa_mark_read"), 2);
}

void TestPresence::markReadClearsNotification()
{
    startSession();
    pushState(QStringLiteral("open"));
    QSignalSpy cleared(session_.data(), SIGNAL(notificationCleared(QString)));
    openChat(jid(1));
    QTRY_COMPARE(fake::count("wa_mark_read"), 1);
    QTRY_COMPARE(cleared.count(), 1);
    QCOMPARE(cleared.at(0).at(0).toString(), jid(1));
    // Неудача - уведомление остаётся.
    fake::fail("wa_mark_read", QString(), QStringLiteral("not connected"));
    message(jid(1), QStringLiteral("m1"), QString());
    QTRY_COMPARE(fake::count("wa_mark_read"), 2);
    QTest::qWait(100);
    QCOMPARE(cleared.count(), 1);
}

// ----- «печатает…» в списке -----

void TestPresence::listTypingTimesOut()
{
    startSession();
    session_->setTypingTimeout(kTypingMs);
    pushState(QStringLiteral("open"));
    ChatListModel *m = session_->chats();
    const int role = ChatListModel::PreviewTextRole;
    presence(jid(1), jid(1), QStringLiteral("composing"));
    QCOMPARE(m->data(m->index(0), role).toString(), QStringLiteral("печатает…"));
    QTRY_COMPARE(m->data(m->index(0), role).toString(), QStringLiteral("привет"));
}

void TestPresence::listTypingPerParticipant()
{
    startSession();
    pushState(QStringLiteral("open"));
    ChatListModel *m = session_->chats();
    const int role = ChatListModel::PreviewTextRole;
    presence(group(), jid(5), QStringLiteral("composing"));
    QCOMPARE(m->data(m->index(1), role).toString(), QStringLiteral("Иван печатает…"));
    presence(group(), jid(6), QStringLiteral("available"));   // «пауза» другого - не гасит
    QCOMPARE(m->data(m->index(1), role).toString(), QStringLiteral("Иван печатает…"));
    presence(group(), jid(6), QStringLiteral("composing"));
    QCOMPARE(m->data(m->index(1), role).toString(), QStringLiteral("2 печатают…"));
    presence(group(), jid(5), QStringLiteral("paused"));
    QCOMPARE(m->data(m->index(1), role).toString(), QStringLiteral("Пётр печатает…"));
}

void TestPresence::listTypingEndsWithMessageAndDisconnect()
{
    startSession();
    pushState(QStringLiteral("open"));
    ChatListModel *m = session_->chats();
    const int role = ChatListModel::PreviewTextRole;
    presence(jid(1), jid(1), QStringLiteral("composing"));
    message(jid(1), QStringLiteral("m1"), QString());     // написал - не печатает
    QCOMPARE(m->data(m->index(0), role).toString(), QStringLiteral("привет"));
    presence(group(), jid(5), QStringLiteral("composing"));
    presence(group(), jid(6), QStringLiteral("composing"));
    message(group(), QStringLiteral("g1"), jid(6));       // Пётр написал - печатает только Иван
    QCOMPARE(m->data(m->index(1), role).toString(), QStringLiteral("Иван печатает…"));
    pushState(QStringLiteral("waiting"));                 // «паузы» после разрыва не будет
    QCOMPARE(m->data(m->index(1), role).toString(), QStringLiteral("ужин в 7"));
}

QTEST_GUILESS_MAIN(TestPresence)
#include "tst_presence.moc"
