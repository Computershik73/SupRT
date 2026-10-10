// Уведомления о сообщениях (client/session: WaSession::notifyMessage,
// notificationCleared, notificationsCleared) против поддельного ядра.
//
// Правила - Sup (notify/alerts.cpp collect() и shouldShow(), tst_alerts):
// только живое входящее (notify от ядра); без звука до срока и навсегда, в
// архиве - молча, а истёкший срок - снова со звуком; последнее своё - молча;
// чат перед глазами - молча, пока приложение впереди (видно И активно); один
// показ на чат, с числом непрочитанных; новый собеседник - по имени из
// WhatsApp; служебная строка - только пропущенный звонок; пустое - «Сообщение».
// Уборка: прочитали здесь, на телефоне, пока нас не было, - его уведомление;
// отвязка - все.
// После ревью: «последнее своё» глушит, только если своё новее сообщения
// (пропущенный звонок после нашего сообщения, написанное до нашего ответа и
// дошедшее позже - со звуком); во время поиска решения - по свежей строке
// от ядра, а не по замершей выборке.
//
// Решение - через WaSession::kNotifyDelayMs после сообщения: строка чата к
// этому времени свежая. Поэтому события одного обновления ядра (сообщение,
// затем его чат) тест кладёт пачкой (pushAll), как их и шлёт ядро.

#include <QtTest/QtTest>

#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QTemporaryDir>

#include "chatsession.h"
#include "json/jsonread.h"
#include "log/log.h"
#include "session.h"
#include "support/fake.h"
#include "support/testutil.h"
#include "text/names.h"
#include "wa/coreapi.h"
#include "wa/waclient.h"

using namespace wa;
using testutil::Chat;

class TestNotify : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();
    void cleanup();

    void liveIncoming();
    void onlyWhatCoreMarks();
    void silentChats_data();
    void silentChats();
    void unarchivedByTheMessage();
    void systemLinesAndEmptyBodies_data();
    void systemLinesAndEmptyBodies();
    void groupSender();
    void chatOnScreen();
    void chatOpenedAtMessageIsOnScreen();
    void onePerChatWithCount();
    void newContactTitledWithItsName();
    void lastFromMeIsQuiet();
    void ownOlderLastIsNotAReply();
    void readHereOrOnPhoneClears();
    void readWhileAwayClears();
    void logoutClearsAll();
    void searchKeepsDecisionsFresh();

private:
    WaSession *start(const QJsonArray &list, const QJsonArray &archived = QJsonArray());
    void pushAll(const QList<QJsonObject> &events);
    // Сколько notifyMessage пришло за срок отсрочки (с запасом).
    int settle(QSignalSpy &spy);

    QScopedPointer<QTemporaryDir> dir_;
    QScopedPointer<WaSession> session_;
};

namespace {

const qint64 kBase = 1727280000;
const int kDelayMs = 80;

QString jid(int i)
{
    return QStringLiteral("7900%1@s.whatsapp.net").arg(i, 7, 10, QLatin1Char('0'));
}

const char *const kGroup = "120363@g.us";

QString group()
{
    return QLatin1String(kGroup);
}

QString chatsQuery(bool archived, const QString &search = QString())
{
    return QStringLiteral("{\"archived\":%1,\"limit\":500,\"search\":\"%2\"}")
        .arg(archived ? QStringLiteral("true") : QStringLiteral("false")).arg(search);
}

QJsonObject textMessage(const QString &id, const QString &text)
{
    QJsonObject m;
    m.insert(QStringLiteral("id"), id);
    m.insert(QStringLiteral("kind"), QStringLiteral("text"));
    m.insert(QStringLiteral("ts"), double(kBase));
    if (!text.isEmpty())
        m.insert(QStringLiteral("text"), text);
    return m;
}

QJsonObject messageEvent(const QString &chat, QJsonObject message, bool notify)
{
    message.insert(QStringLiteral("chat"), chat);
    QJsonObject e = testutil::event(QStringLiteral("message"));
    e.insert(QStringLiteral("chat"), chat);
    e.insert(QStringLiteral("message"), message);
    if (notify)
        e.insert(QStringLiteral("notify"), true);
    return e;
}

QJsonObject systemMessage(const QString &id, int stub)
{
    QJsonObject m;
    m.insert(QStringLiteral("id"), id);
    m.insert(QStringLiteral("kind"), QStringLiteral("system"));
    QJsonObject extra;
    extra.insert(QStringLiteral("stub"), stub);
    m.insert(QStringLiteral("extra"), extra);
    return m;
}

} // namespace

void TestNotify::initTestCase()
{
    qRegisterMetaType<QVector<int> >("QVector<int>");
    QString error;
    QVERIFY2(loadCore(&error), qPrintable(error));
}

void TestNotify::init()
{
    fake::reset();
    dir_.reset(new QTemporaryDir);
    QVERIFY(dir_->isValid());
    Log::open(dir_->path(), QStringLiteral("0.2.0.7"));
}

void TestNotify::cleanup()
{
    session_.reset();
    Log::flush();
}

WaSession *TestNotify::start(const QJsonArray &list, const QJsonArray &archived)
{
    fake::answer("wa_get_chats", chatsQuery(false), list);
    fake::answer("wa_get_chats", chatsQuery(true), archived);
    ::fake_set_registered(1);
    session_.reset(new WaSession);
    session_->setLocalFolder(QDir::toNativeSeparators(dir_->path()));
    session_->setAppVersion(QStringLiteral("0.2.0.7"));
    session_->setNotifyDelay(kDelayMs);
    if (!session_->start())
        return nullptr;
    // Список при запуске (чаты, потом архив) - и оба ответа разобраны.
    // Соединение не открываем: уведомления от него не зависят, а второе
    // перечитывание обгоняло бы первое (ответ устаревшего поколения отброшен).
    QElapsedTimer waited;
    waited.start();
    while (fake::count("wa_get_chats") < 2 && waited.elapsed() < 10000)
        QTest::qWait(10);
    QTest::qWait(100);
    return fake::count("wa_get_chats") >= 2 ? session_.data() : nullptr;
}

void TestNotify::pushAll(const QList<QJsonObject> &events)
{
    // Одним обновлением ядра: насос отдаёт их одной пачкой.
    QSignalSpy batch(session_->client(), SIGNAL(batchDone()));
    ::fake_hold_events(1);
    for (int i = 0; i < events.size(); ++i)
        fake::push(events.at(i));
    ::fake_hold_events(0);
    QTRY_VERIFY(batch.count() >= 1);
    QTRY_COMPARE(::fake_pending_events(), 0);
}

int TestNotify::settle(QSignalSpy &spy)
{
    QTest::qWait(kDelayMs * 3);
    return spy.count();
}

void TestNotify::liveIncoming()
{
    WaSession *s = start(QJsonArray() << Chat(jid(1), QStringLiteral("Анна"), kBase - 60).json());
    QVERIFY(s);
    s->setNotifyDelay(int(WaSession::kNotifyDelayMs));
    s->setVisible(false);
    QSignalSpy notify(s, SIGNAL(notifyMessage(QString,QString,QString)));
    pushAll(QList<QJsonObject>()
            << messageEvent(jid(1), textMessage(QStringLiteral("m1"), QStringLiteral("*привет*")), true)
            << testutil::chatEvent(Chat(jid(1), QStringLiteral("Анна"), kBase).unread(1)));
    QCOMPARE(notify.count(), 0);                          // не сразу: ждём свежую строку чата
    QTRY_COMPARE(notify.count(), 1);
    QCOMPARE(notify.at(0).at(0).toString(), jid(1));
    QCOMPARE(notify.at(0).at(1).toString(), QStringLiteral("Анна"));
    QCOMPARE(notify.at(0).at(2).toString(), QStringLiteral("привет"));   // без разметки
}

void TestNotify::onlyWhatCoreMarks()
{
    // notify - только живое входящее: своё, история и обновления - без него.
    WaSession *s = start(QJsonArray() << Chat(jid(1), QStringLiteral("Анна"), kBase - 60).json());
    QVERIFY(s);
    s->setVisible(false);
    QSignalSpy notify(s, SIGNAL(notifyMessage(QString,QString,QString)));
    QJsonObject own = textMessage(QStringLiteral("m1"), QStringLiteral("моё"));
    own.insert(QStringLiteral("fromMe"), true);
    pushAll(QList<QJsonObject>()
            << messageEvent(jid(1), own, false)
            << messageEvent(jid(1), textMessage(QStringLiteral("m2"), QStringLiteral("из истории")), false)
            << testutil::chatEvent(Chat(jid(1), QStringLiteral("Анна"), kBase).unread(1)));
    QCOMPARE(settle(notify), 0);
}

void TestNotify::silentChats_data()
{
    QTest::addColumn<qint64>("mutedUntil");
    QTest::addColumn<bool>("archived");
    QTest::addColumn<bool>("shown");
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QTest::newRow("loud") << qint64(0) << false << true;
    QTest::newRow("muted for an hour") << now + 3600 * 1000 << false << false;
    QTest::newRow("muted forever") << qint64(-1) << false << false;
    QTest::newRow("mute ran out") << now - 1000 << false << true;   // Sup: снова со звуком
    QTest::newRow("archived") << qint64(0) << true << false;
}

void TestNotify::silentChats()
{
    QFETCH(qint64, mutedUntil);
    QFETCH(bool, archived);
    QFETCH(bool, shown);
    Chat row(jid(1), QStringLiteral("Анна"), kBase);
    row.unread(1);
    if (mutedUntil != 0)
        row.mutedUntil(mutedUntil);
    if (archived)
        row.archived();
    WaSession *s = start(QJsonArray(), QJsonArray());
    QVERIFY(s);
    s->setVisible(false);
    QSignalSpy notify(s, SIGNAL(notifyMessage(QString,QString,QString)));
    pushAll(QList<QJsonObject>()
            << messageEvent(jid(1), textMessage(QStringLiteral("m1"), QStringLiteral("эй")), true)
            << testutil::chatEvent(row.json()));
    QCOMPARE(settle(notify), shown ? 1 : 0);
}

void TestNotify::unarchivedByTheMessage()
{
    // «Архив без новых сообщений» выключен на телефоне: новое сообщение
    // разархивирует чат - событием чуть позже самого сообщения. Решение
    // ждёт его, и уведомление есть; оставшийся в архиве - молчит.
    WaSession *s = start(QJsonArray(), QJsonArray() << Chat(jid(1), QStringLiteral("Анна"), kBase - 60).archived().json());
    QVERIFY(s);
    s->setNotifyDelay(400);
    s->setVisible(false);
    QSignalSpy notify(s, SIGNAL(notifyMessage(QString,QString,QString)));
    pushAll(QList<QJsonObject>()
            << messageEvent(jid(1), textMessage(QStringLiteral("m1"), QStringLiteral("эй")), true)
            << testutil::chatEvent(Chat(jid(1), QStringLiteral("Анна"), kBase).unread(1).archived()));
    pushAll(QList<QJsonObject>() << testutil::chatEvent(Chat(jid(1), QStringLiteral("Анна"), kBase).unread(1)));
    QTRY_COMPARE(notify.count(), 1);
    QCOMPARE(notify.at(0).at(2).toString(), QStringLiteral("эй"));

    pushAll(QList<QJsonObject>()
            << messageEvent(jid(2), textMessage(QStringLiteral("m2"), QStringLiteral("ау")), true)
            << testutil::chatEvent(Chat(jid(2), QStringLiteral("Борис"), kBase).unread(1).archived()));
    QTest::qWait(600);
    QCOMPARE(notify.count(), 1);
}

void TestNotify::systemLinesAndEmptyBodies_data()
{
    QTest::addColumn<QJsonObject>("message");
    QTest::addColumn<QString>("body");      // пусто - уведомления нет
    QTest::newRow("missed call") << systemMessage(QStringLiteral("c1"), 40) << QStringLiteral("Пропущенный звонок");
    QTest::newRow("missed video call") << systemMessage(QStringLiteral("c2"), 41)
                                       << QStringLiteral("Пропущенный видеозвонок");
    QTest::newRow("missed group call") << systemMessage(QStringLiteral("c3"), 45)
                                       << QStringLiteral("Пропущенный групповой звонок");
    QTest::newRow("missed group video") << systemMessage(QStringLiteral("c4"), 46)
                                        << QStringLiteral("Пропущенный групповой видеозвонок");
    QTest::newRow("number changed") << systemMessage(QStringLiteral("s1"), 42) << QString();
    QTest::newRow("group created") << systemMessage(QStringLiteral("s2"), 20) << QString();
    QJsonObject deleted = textMessage(QStringLiteral("d1"), QString());
    deleted.insert(QStringLiteral("kind"), QStringLiteral("deleted"));
    QTest::newRow("deleted") << deleted << QString();
    QJsonObject unknown = textMessage(QStringLiteral("u1"), QString());
    unknown.insert(QStringLiteral("kind"), QStringLiteral("unsupported"));
    QTest::newRow("unsupported") << unknown << QStringLiteral("Сообщение");
    QTest::newRow("empty text") << textMessage(QStringLiteral("e1"), QString()) << QStringLiteral("Сообщение");
    QJsonObject photo = textMessage(QStringLiteral("p1"), QString());
    photo.insert(QStringLiteral("kind"), QStringLiteral("image"));
    QTest::newRow("photo") << photo << QStringLiteral("Фото");
    QJsonObject caption = photo;
    caption.insert(QStringLiteral("text"), QStringLiteral("закат"));
    QTest::newRow("photo with caption") << caption << QStringLiteral("закат");
}

void TestNotify::systemLinesAndEmptyBodies()
{
    QFETCH(QJsonObject, message);
    QFETCH(QString, body);
    WaSession *s = start(QJsonArray() << Chat(jid(1), QStringLiteral("Анна"), kBase - 60).json());
    QVERIFY(s);
    s->setVisible(false);
    QSignalSpy notify(s, SIGNAL(notifyMessage(QString,QString,QString)));
    pushAll(QList<QJsonObject>() << messageEvent(jid(1), message, true)
                                 << testutil::chatEvent(Chat(jid(1), QStringLiteral("Анна"), kBase).unread(1)));
    QCOMPARE(settle(notify), body.isEmpty() ? 0 : 1);
    if (!body.isEmpty())
        QCOMPARE(notify.at(0).at(2).toString(), body);
}

void TestNotify::groupSender()
{
    WaSession *s = start(QJsonArray() << Chat(group(), QStringLiteral("Семья"), kBase - 60).group().json());
    QVERIFY(s);
    s->setVisible(false);
    QSignalSpy notify(s, SIGNAL(notifyMessage(QString,QString,QString)));
    QJsonObject named = textMessage(QStringLiteral("g1"), QStringLiteral("ужин в 7"));
    named.insert(QStringLiteral("sender"), jid(5));
    named.insert(QStringLiteral("senderName"), QStringLiteral("Иван"));
    pushAll(QList<QJsonObject>() << messageEvent(group(), named, true)
                                 << testutil::chatEvent(Chat(group(), QStringLiteral("Семья"), kBase).group().unread(1)));
    QTRY_COMPARE(notify.count(), 1);
    QCOMPARE(notify.at(0).at(1).toString(), QStringLiteral("Семья"));
    QCOMPARE(notify.at(0).at(2).toString(), QStringLiteral("Иван: ужин в 7"));
    // Без имени - номер (Sup).
    QJsonObject anonymous = textMessage(QStringLiteral("g2"), QStringLiteral("я тоже"));
    anonymous.insert(QStringLiteral("sender"), jid(6));
    pushAll(QList<QJsonObject>() << messageEvent(group(), anonymous, true)
                                 << testutil::chatEvent(Chat(group(), QStringLiteral("Семья"), kBase + 1).group().unread(1)));
    QTRY_COMPARE(notify.count(), 2);
    QCOMPARE(notify.at(1).at(2).toString(), QStringLiteral("+7 900 000-00-06: я тоже"));
}

void TestNotify::chatOnScreen()
{
    WaSession *s = start(QJsonArray() << Chat(jid(1), QStringLiteral("Анна"), kBase - 60).json());
    QVERIFY(s);
    s->setActiveChat(jid(1));
    QSignalSpy notify(s, SIGNAL(notifyMessage(QString,QString,QString)));
    QList<QJsonObject> events;
    events << messageEvent(jid(1), textMessage(QStringLiteral("m1"), QStringLiteral("эй")), true)
           << testutil::chatEvent(Chat(jid(1), QStringLiteral("Анна"), kBase).unread(1));
    // Перед глазами, приложение впереди - молча.
    pushAll(events);
    QCOMPARE(settle(notify), 0);
    // Окно видно, но позади других (Sup: platformWindow.active) - уже не перед глазами.
    s->setActive(false);
    pushAll(events);
    QCOMPARE(settle(notify), 1);
    // Свёрнуто.
    s->setActive(true);
    s->setVisible(false);
    pushAll(events);
    QCOMPARE(settle(notify), 2);
}

void TestNotify::chatOpenedAtMessageIsOnScreen()
{
    // ui1: страница чата, открытая у сообщения (поиск, «показать в чате»), -
    // параметр «jid\nid»; перед глазами - сам чат: без уведомления (раньше
    // запоминался весь параметр, и чат на экране не узнавался).
    WaSession *s = start(QJsonArray() << Chat(jid(1), QStringLiteral("Анна"), kBase - 60).json());
    QVERIFY(s);
    s->setActiveChat(jid(1) + QStringLiteral("\n3EB0AA11"));
    QCOMPARE(s->activeChat(), jid(1));
    QSignalSpy notify(s, SIGNAL(notifyMessage(QString,QString,QString)));
    QList<QJsonObject> events;
    events << messageEvent(jid(1), textMessage(QStringLiteral("m1"), QStringLiteral("эй")), true)
           << testutil::chatEvent(Chat(jid(1), QStringLiteral("Анна"), kBase).unread(1));
    pushAll(events);
    QCOMPARE(settle(notify), 0);

    // Чат LID слит в этот номер: страница (или запись «назад») с LID - тот
    // же чат, и открывается он номером.
    QJsonObject merged = testutil::event(QStringLiteral("chat_delete"));
    merged.insert(QStringLiteral("chat"), QStringLiteral("5550001@lid"));
    merged.insert(QStringLiteral("mergedInto"), jid(1));
    pushAll(QList<QJsonObject>() << merged);
    QCOMPARE(s->chatFor(QStringLiteral("5550001@lid")), jid(1));
    QCOMPARE(s->chatFor(jid(2)), jid(2));
    s->setActiveChat(QStringLiteral("5550001@lid\n3EB0AA11"));
    QCOMPARE(s->activeChat(), jid(1));
    ChatSession *c = s->openChat(QStringLiteral("5550001@lid"));
    QCOMPARE(c->jid(), jid(1));
    delete c;
    s->setActiveChat(QString());
    QCOMPARE(s->activeChat(), QString());
}

void TestNotify::onePerChatWithCount()
{
    WaSession *s = start(QJsonArray() << Chat(jid(1), QStringLiteral("Анна"), kBase - 60).json()
                                      << Chat(jid(2), QStringLiteral("Борис"), kBase - 120).json());
    QVERIFY(s);
    s->setVisible(false);
    QSignalSpy notify(s, SIGNAL(notifyMessage(QString,QString,QString)));
    pushAll(QList<QJsonObject>()
            << messageEvent(jid(1), textMessage(QStringLiteral("m1"), QStringLiteral("раз")), true)
            << testutil::chatEvent(Chat(jid(1), QStringLiteral("Анна"), kBase).unread(1))
            << messageEvent(jid(1), textMessage(QStringLiteral("m2"), QStringLiteral("два")), true)
            << testutil::chatEvent(Chat(jid(1), QStringLiteral("Анна"), kBase + 1).unread(2))
            << messageEvent(jid(2), textMessage(QStringLiteral("m3"), QStringLiteral("привет")), true)
            << testutil::chatEvent(Chat(jid(2), QStringLiteral("Борис"), kBase + 2).unread(1))
            << messageEvent(jid(1), textMessage(QStringLiteral("m4"), QStringLiteral("три")), true)
            << testutil::chatEvent(Chat(jid(1), QStringLiteral("Анна"), kBase + 3).unread(3)));
    QCOMPARE(settle(notify), 2);                          // одно на чат
    QCOMPARE(notify.at(0).at(0).toString(), jid(2));      // по порядку последних сообщений
    QCOMPARE(notify.at(0).at(1).toString(), QStringLiteral("Борис"));
    QCOMPARE(notify.at(1).at(0).toString(), jid(1));
    QCOMPARE(notify.at(1).at(1).toString(), QStringLiteral("Анна (3)"));   // число непрочитанных
    QCOMPARE(notify.at(1).at(2).toString(), QStringLiteral("три"));        // последнее
}

void TestNotify::newContactTitledWithItsName()
{
    // Новый собеседник: строки ещё нет. Событие его чата (ядро уже записало
    // имя из WhatsApp) - следом за сообщением, и название - из него, а не номер.
    WaSession *s = start(QJsonArray());
    QVERIFY(s);
    s->setVisible(false);
    QSignalSpy notify(s, SIGNAL(notifyMessage(QString,QString,QString)));
    QJsonObject first = textMessage(QStringLiteral("m1"), QStringLiteral("Здравствуйте"));
    first.insert(QStringLiteral("sender"), jid(7));
    first.insert(QStringLiteral("senderName"), QStringLiteral("Вера"));
    pushAll(QList<QJsonObject>() << messageEvent(jid(7), first, true)
                                 << testutil::chatEvent(Chat(jid(7), QStringLiteral("Вера"), kBase).unread(1)));
    QTRY_COMPARE(notify.count(), 1);
    QCOMPARE(notify.at(0).at(1).toString(), QStringLiteral("Вера"));

    // Строки нет вовсе (показан поиск) - имя отправителя у самого сообщения.
    fake::answer("wa_get_chats", QStringLiteral("\"search\":\"zz\""), QJsonArray());
    s->setSearch(QStringLiteral("zz"));
    QTRY_COMPARE(s->chats()->count(), 0);
    QJsonObject other = textMessage(QStringLiteral("m2"), QStringLiteral("Добрый день"));
    other.insert(QStringLiteral("senderName"), QStringLiteral("Глеб"));
    pushAll(QList<QJsonObject>() << messageEvent(jid(8), other, true)
                                 << testutil::chatEvent(Chat(jid(8), QStringLiteral("Глеб"), kBase).unread(1)));
    QTRY_COMPARE(notify.count(), 2);
    QCOMPARE(notify.at(1).at(1).toString(), QStringLiteral("Глеб"));
}

void TestNotify::lastFromMeIsQuiet()
{
    // Ответили с телефона, пока решали: последнее - своё (Sup: m.from_me == 0).
    WaSession *s = start(QJsonArray() << Chat(jid(1), QStringLiteral("Анна"), kBase - 60).json());
    QVERIFY(s);
    s->setVisible(false);
    QSignalSpy notify(s, SIGNAL(notifyMessage(QString,QString,QString)));
    pushAll(QList<QJsonObject>()
            << messageEvent(jid(1), textMessage(QStringLiteral("m1"), QStringLiteral("эй")), true)
            << testutil::chatEvent(Chat(jid(1), QStringLiteral("Анна"), kBase + 5).fromMe(2)));
    QCOMPARE(settle(notify), 0);
    // По id: последним было её, стало наше - ответ (часы телефона тут ни при
    // чём: его время может быть и раньше её).
    pushAll(QList<QJsonObject>() << testutil::chatEvent(Chat(jid(1), QStringLiteral("Анна"), kBase + 6).lastId(QStringLiteral("a1"))));
    QJsonObject m2 = textMessage(QStringLiteral("m2"), QStringLiteral("ау"));
    m2.insert(QStringLiteral("ts"), double(kBase + 10));
    pushAll(QList<QJsonObject>()
            << messageEvent(jid(1), m2, true)
            << testutil::chatEvent(Chat(jid(1), QStringLiteral("Анна"), kBase + 10).unread(1).lastId(QStringLiteral("m2")))
            << testutil::chatEvent(Chat(jid(1), QStringLiteral("Анна"), kBase + 8).unread(1).fromMe(1)
                                       .lastId(QStringLiteral("own2"))));
    QCOMPARE(settle(notify), 0);
}

void TestNotify::ownOlderLastIsNotAReply()
{
    // Наше сообщение - последнее и до входящего: это не ответ на него.
    // Пропущенный звонок последним в хранилище не становится (строка чата
    // так и показывает наше), а написанное собеседником раньше нашего
    // ответа может дойти только теперь (его телефон был без сети).
    WaSession *s = start(QJsonArray() << Chat(jid(1), QStringLiteral("Анна"), kBase - 60).fromMe(4)
                                             .lastId(QStringLiteral("own1")).json());
    QVERIFY(s);
    s->setVisible(false);
    QSignalSpy notify(s, SIGNAL(notifyMessage(QString,QString,QString)));
    QJsonObject call = systemMessage(QStringLiteral("c1"), 40);
    call.insert(QStringLiteral("ts"), double(kBase));
    pushAll(QList<QJsonObject>()
            << messageEvent(jid(1), call, true)
            << testutil::chatEvent(Chat(jid(1), QStringLiteral("Анна"), kBase - 60).fromMe(4)
                                       .lastId(QStringLiteral("own1")).unread(1)));
    QTRY_COMPARE(notify.count(), 1);
    QCOMPARE(notify.at(0).at(2).toString(), QStringLiteral("Пропущенный звонок"));

    QJsonObject late = textMessage(QStringLiteral("m1"), QStringLiteral("я писала раньше"));
    late.insert(QStringLiteral("ts"), double(kBase - 120));
    pushAll(QList<QJsonObject>()
            << messageEvent(jid(1), late, true)
            << testutil::chatEvent(Chat(jid(1), QStringLiteral("Анна"), kBase - 60).fromMe(4)
                                       .lastId(QStringLiteral("own1")).unread(2)));
    QTRY_COMPARE(notify.count(), 2);
    QCOMPARE(notify.at(1).at(1).toString(), QStringLiteral("Анна (2)"));
    QCOMPARE(notify.at(1).at(2).toString(), QStringLiteral("я писала раньше"));
}

void TestNotify::readHereOrOnPhoneClears()
{
    WaSession *s = start(QJsonArray() << Chat(jid(1), QStringLiteral("Анна"), kBase - 60).json()
                                      << Chat(jid(2), QStringLiteral("Борис"), kBase - 120).json());
    QVERIFY(s);
    s->setVisible(false);
    QSignalSpy notify(s, SIGNAL(notifyMessage(QString,QString,QString)));
    QSignalSpy cleared(s, SIGNAL(notificationCleared(QString)));
    pushAll(QList<QJsonObject>()
            << messageEvent(jid(1), textMessage(QStringLiteral("m1"), QStringLiteral("эй")), true)
            << testutil::chatEvent(Chat(jid(1), QStringLiteral("Анна"), kBase).unread(2))
            << messageEvent(jid(2), textMessage(QStringLiteral("m2"), QStringLiteral("ау")), true)
            << testutil::chatEvent(Chat(jid(2), QStringLiteral("Борис"), kBase + 1).unread(1)));
    QTRY_COMPARE(notify.count(), 2);
    QCOMPARE(cleared.count(), 0);

    // Прочитали на телефоне: непрочитанных стало 0.
    pushAll(QList<QJsonObject>() << testutil::chatEvent(Chat(jid(1), QStringLiteral("Анна"), kBase)));
    QCOMPARE(cleared.count(), 1);
    QCOMPARE(cleared.at(0).at(0).toString(), jid(1));
    // Тот же 0 ещё раз - убирать уже нечего.
    pushAll(QList<QJsonObject>() << testutil::chatEvent(Chat(jid(1), QStringLiteral("Анна (имя)"), kBase)));
    QCOMPARE(cleared.count(), 1);

    // Прочитали здесь, из меню списка.
    s->toggleRead(jid(2));
    QTRY_COMPARE(cleared.count(), 2);
    QCOMPARE(cleared.at(1).at(0).toString(), jid(2));

    // Прочитали раньше, чем решили показать: не показывать вовсе.
    pushAll(QList<QJsonObject>()
            << messageEvent(jid(1), textMessage(QStringLiteral("m3"), QStringLiteral("ещё")), true)
            << testutil::chatEvent(Chat(jid(1), QStringLiteral("Анна"), kBase + 2).unread(1))
            << testutil::chatEvent(Chat(jid(1), QStringLiteral("Анна"), kBase + 2)));
    QCOMPARE(settle(notify), 2);
}

void TestNotify::readWhileAwayClears()
{
    // После переподключения список перечитывается; что прочитали на
    // телефоне, пока нас не было, - его уведомление прочь (и после
    // перезапуска приложения, когда оно висит с прошлого раза).
    WaSession *s = start(QJsonArray() << Chat(jid(1), QStringLiteral("Анна"), kBase).unread(4).json()
                                      << Chat(jid(2), QStringLiteral("Борис"), kBase - 1).unread(1).json());
    QVERIFY(s);
    QSignalSpy cleared(s, SIGNAL(notificationCleared(QString)));
    fake::answer("wa_get_chats", chatsQuery(false),
                 QJsonArray() << Chat(jid(1), QStringLiteral("Анна"), kBase).json()
                              << Chat(jid(2), QStringLiteral("Борис"), kBase - 1).unread(1).json());
    pushAll(QList<QJsonObject>() << testutil::stateEvent(QStringLiteral("waiting"), 428, QString()));
    pushAll(QList<QJsonObject>() << testutil::stateEvent(QStringLiteral("open"), 0, QString()));
    QTRY_COMPARE(cleared.count(), 1);
    QCOMPARE(cleared.at(0).at(0).toString(), jid(1));
}

void TestNotify::logoutClearsAll()
{
    WaSession *s = start(QJsonArray() << Chat(jid(1), QStringLiteral("Анна"), kBase - 60).json());
    QVERIFY(s);
    s->setNotifyDelay(400);
    s->setVisible(false);
    QSignalSpy notify(s, SIGNAL(notifyMessage(QString,QString,QString)));
    QSignalSpy all(s, SIGNAL(notificationsCleared()));
    // Пришло - и тут же отвязали: старой учётной записи не показываем ничего.
    fake::answer("wa_get_chats", chatsQuery(false), QJsonArray());
    pushAll(QList<QJsonObject>()
            << messageEvent(jid(1), textMessage(QStringLiteral("m1"), QStringLiteral("эй")), true)
            << testutil::chatEvent(Chat(jid(1), QStringLiteral("Анна"), kBase).unread(1))
            << testutil::stateEvent(QStringLiteral("logged_out"), 401, QStringLiteral("logged out on the phone")));
    QCOMPARE(all.count(), 1);
    QTest::qWait(600);
    QCOMPARE(notify.count(), 0);
}

void TestNotify::searchKeepsDecisionsFresh()
{
    // Строка поиска не пуста: список - выборка, и события чата его не правят
    // (строки в нём замирают, чатов вне выборки нет вовсе). Решать по нему -
    // прочитанный до поиска чат из выборки молчал бы, а чат без звука вне
    // выборки звенел бы.
    WaSession *s = start(QJsonArray() << Chat(jid(1), QStringLiteral("Анна"), kBase - 60).lastId(QStringLiteral("a0")).json()
                                      << Chat(jid(2), QStringLiteral("Борис"), kBase - 120).mutedUntil(-1).json());
    QVERIFY(s);
    fake::answer("wa_get_chats", chatsQuery(false, QStringLiteral("zz")),
                 QJsonArray() << Chat(jid(1), QStringLiteral("Анна"), kBase - 60).lastId(QStringLiteral("a0")).json());
    fake::answer("wa_get_chats", chatsQuery(true, QStringLiteral("zz")), QJsonArray());
    s->setSearch(QStringLiteral("zz"));
    QTRY_COMPARE(fake::count("wa_get_chats"), 4);
    QTRY_COMPARE(s->chats()->count(), 1);
    QTest::qWait(50);
    s->setVisible(false);
    QSignalSpy notify(s, SIGNAL(notifyMessage(QString,QString,QString)));
    QSignalSpy cleared(s, SIGNAL(notificationCleared(QString)));

    pushAll(QList<QJsonObject>()
            << messageEvent(jid(1), textMessage(QStringLiteral("m1"), QStringLiteral("эй")), true)
            << testutil::chatEvent(Chat(jid(1), QStringLiteral("Анна"), kBase).unread(1).lastId(QStringLiteral("m1"))));
    QTRY_COMPARE(notify.count(), 1);
    QCOMPARE(notify.at(0).at(0).toString(), jid(1));
    QCOMPARE(s->chats()->find(jid(1))->unread, 0);         // выборка так и замерла

    pushAll(QList<QJsonObject>()
            << messageEvent(jid(2), textMessage(QStringLiteral("m2"), QStringLiteral("ау")), true)
            << testutil::chatEvent(Chat(jid(2), QStringLiteral("Борис"), kBase + 1).mutedUntil(-1).unread(1)));
    QCOMPARE(settle(notify), 1);                          // без звука, хоть и вне выборки

    // Прочитали на телефоне во время поиска: уведомление - прочь, как и без него.
    pushAll(QList<QJsonObject>() << testutil::chatEvent(Chat(jid(1), QStringLiteral("Анна"), kBase).lastId(QStringLiteral("m1"))));
    QCOMPARE(cleared.count(), 1);
    QCOMPARE(cleared.at(0).at(0).toString(), jid(1));
}

QTEST_GUILESS_MAIN(TestNotify)
#include "tst_notify.moc"
