// client/messagemodel - то, что перенесено из Sup (messagemodel.cpp,
// messageview.cpp) в ui1: порядок как у хранилища, окна правки и «удалить у
// всех», автор цитаты, альбомы (первая строка - сетка, остальные - пустые),
// аватарка автора у последнего пузыря подряд, роли без смены version
// (вспышка, «не скачалось», сыгранная часть голосового), новые страницы снизу.
//
// Каждый шаг - под зеркалом списка (support/listmirror): то, что увидел бы
// XAML через мост, сверяется с data() по всем ролям, и считается, сбросил бы
// мост список (перемещения, вставки от 24 строк).

#include <QtTest/QtTest>

#include <QtCore/QDateTime>

#include "messagemodel.h"
#include "support/listmirror.h"
#include "text/formats.h"
#include "text/names.h"

using namespace wa;

namespace {

const char kChat[] = "79001234567@s.whatsapp.net";
const char kGroup[] = "120363000000000001@g.us";
const char kAnna[] = "79005550001@s.whatsapp.net";
const char kBoris[] = "79005550002@s.whatsapp.net";

qint64 now()
{
    return QDateTime::currentMSecsSinceEpoch() / 1000;
}

QJsonObject msg(const QString &id, qint64 ts, bool fromMe = false, const QString &sender = QString(),
                const QString &chat = QLatin1String(kChat))
{
    QJsonObject m;
    m.insert(QStringLiteral("chat"), chat);
    m.insert(QStringLiteral("id"), id);
    m.insert(QStringLiteral("ts"), double(ts));
    m.insert(QStringLiteral("kind"), QStringLiteral("text"));
    m.insert(QStringLiteral("text"), id);
    if (fromMe) {
        m.insert(QStringLiteral("fromMe"), true);
        m.insert(QStringLiteral("status"), 2);
    }
    if (!sender.isEmpty())
        m.insert(QStringLiteral("sender"), sender);
    return m;
}

QJsonObject photo(const QString &id, qint64 ts, const QString &album, bool fromMe = false,
                  const QString &sender = QString(), const QString &chat = QLatin1String(kChat))
{
    QJsonObject m = msg(id, ts, fromMe, sender, chat);
    m.insert(QStringLiteral("kind"), QStringLiteral("image"));
    m.remove(QStringLiteral("text"));
    if (!album.isEmpty())
        m.insert(QStringLiteral("album"), album);
    QJsonObject media;
    media.insert(QStringLiteral("mime"), QStringLiteral("image/jpeg"));
    media.insert(QStringLiteral("size"), 120000);
    m.insert(QStringLiteral("media"), media);
    return m;
}

QJsonArray newestFirst(const QList<QJsonObject> &oldestFirst)
{
    QJsonArray a;
    for (int i = oldestFirst.size() - 1; i >= 0; --i)
        a.append(oldestFirst.at(i));
    return a;
}

QStringList ids(const MessageModel &m)
{
    QStringList out;
    for (int i = 0; i < m.count(); ++i)
        out << m.at(i).id;
    return out;
}

} // namespace

class TestMessageModel : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void tieBreakById();
    void editAndRevokeWindows();
    void quoteAuthor();
    void albumFlags();
    void albumAcrossPages();
    void albumLeadRebuiltByFollower();
    void authorAvatarAtRunEnd();
    void pageLocalRolesKeepVersion();
    void appendNewerInChunks();
    void placeholderAndSendError();
};

void TestMessageModel::initTestCase()
{
    qRegisterMetaType<QVector<int> >("QVector<int>");
}

void TestMessageModel::tieBreakById()
{
    // Хранилище: ORDER BY ts, id. Живое сообщение той же секунды встаёт
    // туда, где окажется после перечитывания (Sup before()).
    MessageModel m;
    ListMirror mirror(&m, MessageModel::IdRole);
    const qint64 t = 1727280000;
    m.reset(newestFirst(QList<QJsonObject>() << msg(QStringLiteral("A1"), t - 10) << msg(QStringLiteral("C3"), t)));
    m.upsert(msg(QStringLiteral("B2"), t));          // та же секунда, id меньше - перед C3
    m.upsert(msg(QStringLiteral("D4"), t));          // больше - после
    m.upsert(msg(QStringLiteral("A0"), t));          // меньше всех той секунды
    QCOMPARE(ids(m), QStringList() << "A1" << "A0" << "B2" << "C3" << "D4");
    QVERIFY(messageBefore(m.at(1), m.at(2)));
    QCOMPARE(mirror.verify(), QString());
    QCOMPARE(mirror.stats().bridgeResets(), 1);      // только первый reset
}

void TestMessageModel::editAndRevokeWindows()
{
    // Sup actionsOf: правка - 15 минут, «удалить у всех» - 60 часов; у
    // отказанного сервером (status 0) - ни того, ни другого. «Ещё не ушло» (1)
    // - можно: так хранятся и свои из истории телефона.
    const qint64 t = now();
    MessageRow row = MessageRow::fromJson(msg(QStringLiteral("E"), t - 14 * 60, true));
    QVERIFY(row.canEdit());
    QVERIFY(row.canDeleteForEveryone());
    row.ts = t - 16 * 60;
    QVERIFY(!row.canEdit());
    QVERIFY(row.canDeleteForEveryone());
    row.ts = t - 59 * 3600;
    QVERIFY(row.canDeleteForEveryone());
    row.ts = t - 61 * 3600;
    QVERIFY(!row.canDeleteForEveryone());

    row.ts = t - 60;
    row.status = 1;
    QVERIFY(row.canEdit());
    QVERIFY(row.canDeleteForEveryone());
    row.status = 0;
    QVERIFY(!row.canEdit());
    QVERIFY(!row.canDeleteForEveryone());
    QVERIFY(row.sendFailed());

    // Чужое - никогда; удалённое - не удалить снова.
    MessageRow theirs = MessageRow::fromJson(msg(QStringLiteral("T"), t - 60, false, QLatin1String(kAnna)));
    QVERIFY(!theirs.canEdit());
    QVERIFY(!theirs.canDeleteForEveryone());
    QJsonObject gone = msg(QStringLiteral("G"), t - 60, true);
    gone.insert(QStringLiteral("kind"), QStringLiteral("deleted"));
    QVERIFY(!MessageRow::fromJson(gone).canDeleteForEveryone());
}

void TestMessageModel::quoteAuthor()
{
    // «Вы» - только quoted.fromMe; неназванный - собеседник (один на один)
    // или никто (группа); названный - его имя.
    QJsonObject m = msg(QStringLiteral("R"), 100);
    QJsonObject q;
    q.insert(QStringLiteral("id"), QStringLiteral("Q"));
    q.insert(QStringLiteral("text"), QStringLiteral("исходное"));
    m.insert(QStringLiteral("quoted"), q);
    text::Names::remember(QLatin1String(kChat), QStringLiteral("Анна"));
    QCOMPARE(MessageRow::fromJson(m).quoteAuthor(), QStringLiteral("Анна"));

    q.insert(QStringLiteral("fromMe"), true);
    m.insert(QStringLiteral("quoted"), q);
    QCOMPARE(MessageRow::fromJson(m).quoteAuthor(), QStringLiteral("Вы"));

    q.remove(QStringLiteral("fromMe"));
    q.insert(QStringLiteral("sender"), QLatin1String(kBoris));
    q.insert(QStringLiteral("senderName"), QStringLiteral("Борис"));
    m.insert(QStringLiteral("quoted"), q);
    QCOMPARE(MessageRow::fromJson(m).quoteAuthor(), QStringLiteral("Борис"));

    QJsonObject g = msg(QStringLiteral("R2"), 100, false, QLatin1String(kAnna), QLatin1String(kGroup));
    QJsonObject gq;
    gq.insert(QStringLiteral("id"), QStringLiteral("Q2"));
    g.insert(QStringLiteral("quoted"), gq);
    QCOMPARE(MessageRow::fromJson(g).quoteAuthor(), QString());     // в группе не мы и неизвестно кто

    // Роль модели - то же.
    MessageModel model;
    model.reset(QJsonArray() << g);
    QCOMPARE(model.data(model.index(0), MessageModel::QuoteAuthorRole).toString(), QString());
}

void TestMessageModel::albumFlags()
{
    // Sup messageview: подряд с одним album и одним fromMe - один пузырь в
    // первой строке, остальные - пустые.
    MessageModel m;
    ListMirror mirror(&m, MessageModel::IdRole);
    const qint64 t = 1727280000;
    QList<QJsonObject> rows;
    rows << msg(QStringLiteral("T0"), t - 100);
    for (int i = 1; i <= 5; ++i)
        rows << photo(QStringLiteral("P%1").arg(i), t + i, QStringLiteral("ALB"));
    rows << msg(QStringLiteral("T9"), t + 100);
    m.reset(newestFirst(rows));
    QCOMPARE(m.count(), 7);
    QVERIFY(!m.at(0).albumLead());
    QVERIFY(m.at(1).albumLead());
    QCOMPARE(m.at(1).albumIds, QStringList() << "P1" << "P2" << "P3" << "P4" << "P5");
    for (int i = 2; i <= 5; ++i)
        QVERIFY(m.at(i).albumFollower);
    QVERIFY(!m.at(6).albumFollower);

    // Ещё одно фото альбома пришло позже (по времени - внутрь): первая строка
    // знает его, новое - пустое; список без сброса.
    const int leadVersion = m.at(1).version;
    m.upsert(photo(QStringLiteral("P6"), t + 6, QStringLiteral("ALB")));
    QCOMPARE(m.at(1).albumIds.size(), 6);
    QVERIFY(m.at(1).version != leadVersion);
    QVERIFY(m.find(QStringLiteral("P6"))->albumFollower);

    // Строку альбома удалили у меня - первая строка без неё.
    m.remove(QStringLiteral("P3"));
    QCOMPARE(m.at(1).albumIds, QStringList() << "P1" << "P2" << "P4" << "P5" << "P6");

    // Первую удалили - первой становится следующая.
    m.remove(QStringLiteral("P1"));
    QVERIFY(m.find(QStringLiteral("P2"))->albumLead());
    QVERIFY(!m.find(QStringLiteral("P2"))->albumFollower);
    QCOMPARE(m.find(QStringLiteral("P2"))->albumIds.size(), 4);

    // Альбом другой стороны (наш) с тем же album - отдельно (Sup: fromMe).
    MessageModel two;
    two.reset(newestFirst(QList<QJsonObject>() << photo(QStringLiteral("A"), t, QStringLiteral("X"))
                                                << photo(QStringLiteral("B"), t + 1, QStringLiteral("X"), true)));
    QVERIFY(!two.at(0).albumLead());
    QVERIFY(!two.at(1).albumFollower);
    // Одно фото с album - обычная картинка.
    QCOMPARE(two.at(0).albumIds, QStringList());

    QCOMPARE(mirror.verify(), QString());
    QCOMPARE(mirror.stats().bridgeResets(), 1);
}

void TestMessageModel::albumAcrossPages()
{
    // Старшая страница кончается началом альбома, который продолжается в
    // показанной: первой строкой становится старшая, бывшая первая - пустой.
    MessageModel m;
    ListMirror mirror(&m, MessageModel::IdRole);
    const qint64 t = 1727280000;
    m.reset(newestFirst(QList<QJsonObject>() << photo(QStringLiteral("P3"), t + 3, QStringLiteral("ALB"))
                                             << photo(QStringLiteral("P4"), t + 4, QStringLiteral("ALB"))));
    QVERIFY(m.at(0).albumLead());
    m.prependOlder(newestFirst(QList<QJsonObject>() << msg(QStringLiteral("T0"), t)
                                                    << photo(QStringLiteral("P1"), t + 1, QStringLiteral("ALB"))
                                                    << photo(QStringLiteral("P2"), t + 2, QStringLiteral("ALB"))));
    QCOMPARE(ids(m), QStringList() << "T0" << "P1" << "P2" << "P3" << "P4");
    QCOMPARE(m.at(1).albumIds, QStringList() << "P1" << "P2" << "P3" << "P4");
    QVERIFY(m.at(3).albumFollower);
    QVERIFY(!m.at(3).albumLead());
    QCOMPARE(mirror.verify(), QString());
}

void TestMessageModel::albumLeadRebuiltByFollower()
{
    // Фото альбома скачалось или не скачалось - сетку рисует первая строка:
    // её version меняется.
    MessageModel m;
    const qint64 t = 1727280000;
    m.reset(newestFirst(QList<QJsonObject>() << photo(QStringLiteral("P1"), t + 1, QStringLiteral("ALB"))
                                             << photo(QStringLiteral("P2"), t + 2, QStringLiteral("ALB"))));
    int lead = m.at(0).version;
    m.setMediaPath(QStringLiteral("P2"), QStringLiteral("C:\\x\\p2.jpg"));
    QVERIFY(m.at(0).version != lead);
    lead = m.at(0).version;
    m.setFailed(QStringLiteral("P2"), true);
    QVERIFY(m.at(0).version != lead);
}

void TestMessageModel::authorAvatarAtRunEnd()
{
    // Sup messageview: аватарка автора - у последнего пузыря подряд от него
    // (через альбом), только чужие в группе.
    MessageModel m;
    ListMirror mirror(&m, MessageModel::IdRole);
    m.setGroup(true);
    const qint64 t = 1727280000;
    const QString anna = QLatin1String(kAnna);
    const QString boris = QLatin1String(kBoris);
    const QString group = QLatin1String(kGroup);
    m.reset(newestFirst(QList<QJsonObject>() << msg(QStringLiteral("A1"), t, false, anna, group)
                                             << msg(QStringLiteral("A2"), t + 1, false, anna, group)
                                             << msg(QStringLiteral("B1"), t + 2, false, boris, group)
                                             << msg(QStringLiteral("M1"), t + 3, true, QString(), group)));
    QVERIFY(!m.at(0).showAvatar);
    QVERIFY(m.at(1).showAvatar);
    QVERIFY(m.at(2).showAvatar);
    QVERIFY(!m.at(3).showAvatar);       // своё - без аватарки
    // Борис пишет ещё - аватарка переходит к новому.
    m.upsert(msg(QStringLiteral("B2"), t + 2, false, boris, group));
    QVERIFY(!m.find(QStringLiteral("B1"))->showAvatar);
    QVERIFY(m.find(QStringLiteral("B2"))->showAvatar);
    // Роль avatar - только у строк с аватаркой (без кэша - пусто).
    QCOMPARE(m.data(m.index(0), MessageModel::AvatarRole).toString(), QString());
    // Не группа - никогда.
    MessageModel single;
    single.reset(QJsonArray() << msg(QStringLiteral("X"), t, false, anna));
    QVERIFY(!single.at(0).showAvatar);
    QCOMPARE(mirror.verify(), QString());
}

void TestMessageModel::pageLocalRolesKeepVersion()
{
    // Вспышка, «не скачалось», голосовое - свои роли, version тот же (пузырь
    // меняет свою часть, не перестраиваясь).
    MessageModel m;
    ListMirror mirror(&m, MessageModel::IdRole);
    m.reset(newestFirst(QList<QJsonObject>() << msg(QStringLiteral("A"), 100) << photo(QStringLiteral("P"), 200, QString())));
    const int a = m.at(0).version;
    const int p = m.at(1).version;
    QSignalSpy data(&m, SIGNAL(dataChanged(QModelIndex,QModelIndex,QVector<int>)));
    m.setFlash(QStringLiteral("A"));
    QCOMPARE(m.data(m.index(0), MessageModel::FlashRole).toBool(), true);
    m.setFlash(QStringLiteral("P"));
    QCOMPARE(m.data(m.index(0), MessageModel::FlashRole).toBool(), false);
    QCOMPARE(m.data(m.index(1), MessageModel::FlashRole).toBool(), true);
    m.setFlash(QString());
    QCOMPARE(m.data(m.index(1), MessageModel::FlashRole).toBool(), false);
    m.setFailed(QStringLiteral("P"), true);
    QCOMPARE(m.data(m.index(1), MessageModel::FailedRole).toBool(), true);
    m.setVoicePosition(QStringLiteral("A"), 0.25, QStringLiteral("0:03 / 0:12"));
    QCOMPARE(m.data(m.index(0), MessageModel::VoicePosRole).toDouble(), 0.25);
    QCOMPARE(m.data(m.index(0), MessageModel::VoiceTimeRole).toString(), QStringLiteral("0:03 / 0:12"));
    m.setVoicePosition(QStringLiteral("A"), -1.0, QString());
    QCOMPARE(m.data(m.index(0), MessageModel::VoicePosRole).toDouble(), -1.0);
    QCOMPARE(m.at(0).version, a);
    QCOMPARE(m.at(1).version, p);
    for (int i = 0; i < data.size(); ++i) {
        const QVector<int> roles = data.at(i).at(2).value<QVector<int> >();
        QVERIFY(!roles.contains(MessageModel::VersionRole));
    }
    // Скачалось - «не скачалось» гаснет само (а вид - новый).
    m.setMediaPath(QStringLiteral("P"), QStringLiteral("C:\\x\\p.jpg"));
    QCOMPARE(m.data(m.index(1), MessageModel::FailedRole).toBool(), false);
    // Обновление ядра оставляет страничное.
    m.setFailed(QStringLiteral("A"), true);
    QJsonObject edited = msg(QStringLiteral("A"), 100);
    edited.insert(QStringLiteral("text"), QStringLiteral("правка"));
    m.update(edited);
    QCOMPARE(m.at(0).failed, true);
    QCOMPARE(mirror.verify(), QString());
}

void TestMessageModel::appendNewerInChunks()
{
    // Переход к старому сообщению: новее - снизу, кусками меньше 24 строк
    // (мост не сбрасывает список), уже показанное не повторяется.
    MessageModel m;
    ListMirror mirror(&m, MessageModel::IdRole);
    const qint64 t = 1727280000;
    m.reset(newestFirst(QList<QJsonObject>() << msg(QStringLiteral("M000"), t)));
    QList<QJsonObject> newer;
    newer << msg(QStringLiteral("M000"), t);
    for (int i = 1; i <= 50; ++i)
        newer << msg(QStringLiteral("M%1").arg(i, 3, 10, QLatin1Char('0')), t + i);
    mirror.clearStats();
    m.appendNewer(newestFirst(newer));
    QCOMPARE(m.count(), 51);
    QCOMPARE(m.at(50).id, QStringLiteral("M050"));
    QCOMPARE(mirror.stats().bridgeResets(), 0);
    QVERIFY(mirror.stats().maxBlock < 24);
    QCOMPARE(mirror.verify(), QString());
}

void TestMessageModel::placeholderAndSendError()
{
    MessageModel m;
    QJsonObject hidden = msg(QStringLiteral("H"), 100, false, QLatin1String(kAnna));
    hidden.insert(QStringLiteral("kind"), QStringLiteral("placeholder"));
    hidden.remove(QStringLiteral("text"));
    QJsonObject refused = msg(QStringLiteral("F"), 200, true);
    refused.insert(QStringLiteral("status"), 0);
    refused.insert(QStringLiteral("sendError"), QStringLiteral("463"));
    m.reset(newestFirst(QList<QJsonObject>() << hidden << refused));
    QVERIFY(m.data(m.index(0), Qt::DisplayRole).toString().endsWith(text::placeholderText()));
    QCOMPARE(m.at(1).sendError, QStringLiteral("463"));
    QVERIFY(m.at(1).sendFailed());
    QCOMPARE(m.data(m.index(1), MessageModel::TicksRole).toString(), QStringLiteral("!"));
}

QTEST_GUILESS_MAIN(TestMessageModel)
#include "tst_messagemodel.moc"
