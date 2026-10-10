// client/messagemodel - то, что перенесено из Sup (messagemodel.cpp,
// messageview.cpp) в ui1: порядок как у хранилища (одна секунда - по приходу,
// seq), окна правки и «удалить у всех», автор цитаты, альбомы (первая строка
// - сетка, остальные - пустые; к какой строке переходить), аватарка автора у
// последнего пузыря подряд и ширина пузыря под неё, роли без смены version
// (вспышка, «не скачалось», сыгранная часть голосового), новые страницы
// снизу, строка неотправленного.
// ui2: ход передачи вложения (роль progress без смены version; у альбома - в
// первой строке, всех его передач), что останавливать по «✕».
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

// Как пишет ядро: seq - rowid строки хранилища (порядок прихода).
QJsonObject seqMsg(const QString &id, qint64 ts, qint64 seq)
{
    QJsonObject m = msg(id, ts);
    m.insert(QStringLiteral("seq"), double(seq));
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
    void sameSecondByArrival();
    void albumLeadOf();
    void bubbleWidthLeavesRoomForAvatar();
    void editAndRevokeWindows();
    void quoteAuthor();
    void albumFlags();
    void albumAcrossPages();
    void albumLeadRebuiltByFollower();
    void authorAvatarAtRunEnd();
    void pageLocalRolesKeepVersion();
    void appendNewerInChunks();
    void placeholderAndSendError();
    // ui2
    void transferProgressRole();
    void albumProgressInLead();
};

void TestMessageModel::initTestCase()
{
    qRegisterMetaType<QVector<int> >("QVector<int>");
}

void TestMessageModel::sameSecondByArrival()
{
    // Хранилище: ORDER BY ts, rowid (Sup: m.ts, m.id с целым id), seq в JSON.
    // Сообщения одной секунды - в том порядке, в каком пришли, а не по
    // случайному id WhatsApp (3EB0F…, 3EB01…, BAE5…): «Привет» и следом «Как
    // дела?» не меняются местами ни сразу, ни после перечитывания.
    MessageModel m;
    ListMirror mirror(&m, MessageModel::IdRole);
    const qint64 t = 1727280000;
    m.reset(newestFirst(QList<QJsonObject>() << seqMsg(QStringLiteral("A1"), t - 10, 5)
                                             << seqMsg(QStringLiteral("3EB0F1"), t, 10)));
    m.upsert(seqMsg(QStringLiteral("3EB01A"), t, 11));    // пришло следом - после, хоть id и «меньше»
    m.upsert(seqMsg(QStringLiteral("BAE500"), t, 12));
    m.upsert(seqMsg(QStringLiteral("00HIST"), t, 8));      // история той же секунды, сохранена раньше
    QCOMPARE(ids(m), QStringList() << "A1" << "00HIST" << "3EB0F1" << "3EB01A" << "BAE500");
    QVERIFY(messageBefore(m.at(2), m.at(3)));
    QVERIFY(!messageBefore(m.at(3), m.at(2)));
    // Без seq (неизвестно, когда пришло) - после соседей своей секунды, как
    // живое новое; раньше по времени - на своё место.
    m.upsert(msg(QStringLiteral("000000"), t));
    QCOMPARE(m.at(5).id, QStringLiteral("000000"));
    m.upsert(msg(QStringLiteral("ZZZZZZ"), t - 5));
    QCOMPARE(m.at(1).id, QStringLiteral("ZZZZZZ"));
    // Обновление (эхо своего, статус, правка) - на месте, seq остаётся.
    QJsonObject again = seqMsg(QStringLiteral("3EB0F1"), t, 10);
    again.insert(QStringLiteral("text"), QStringLiteral("Привет!"));
    m.upsert(again);
    QCOMPARE(m.at(3).id, QStringLiteral("3EB0F1"));
    QJsonObject noSeq = msg(QStringLiteral("3EB01A"), t);
    noSeq.insert(QStringLiteral("text"), QStringLiteral("Как дела?"));
    m.update(noSeq);
    QCOMPARE(m.find(QStringLiteral("3EB01A"))->seq, qint64(11));
    QCOMPARE(mirror.verify(), QString());
    QCOMPARE(mirror.stats().bridgeResets(), 1);      // только первый reset
}

void TestMessageModel::albumLeadOf()
{
    // Переход к 3-му фото альбома: прокрутка и вспышка - у первой строки
    // альбома (Sup MessageView::flash: leader(row)), ведомые пусты.
    MessageModel m;
    const qint64 t = 1727280000;
    m.reset(newestFirst(QList<QJsonObject>() << msg(QStringLiteral("T0"), t)
                                             << photo(QStringLiteral("P1"), t + 1, QStringLiteral("ALB"))
                                             << photo(QStringLiteral("P2"), t + 2, QStringLiteral("ALB"))
                                             << photo(QStringLiteral("P3"), t + 3, QStringLiteral("ALB"))));
    QCOMPARE(m.leadOf(QStringLiteral("P3")), QStringLiteral("P1"));
    QCOMPARE(m.leadOf(QStringLiteral("P2")), QStringLiteral("P1"));
    QCOMPARE(m.leadOf(QStringLiteral("P1")), QStringLiteral("P1"));
    QCOMPARE(m.leadOf(QStringLiteral("T0")), QStringLiteral("T0"));
    QCOMPARE(m.leadOf(QStringLiteral("nope")), QString());
}

void TestMessageModel::bubbleWidthLeavesRoomForAvatar()
{
    // Чужой пузырь группы стоит за колонкой аватарки (52 + 4 слева, 48
    // справа): шириной он на этот отступ меньше, и фото, видео и альбом
    // (ширина пузыря - 20 на поля) помещаются - на телефоне в 400 точек их
    // правый край больше не обрезан (Sup: maxText = w*3/4 - pad - indent).
    const double widths[] = { 320, 360, 400, 480, 540, 768, 1024, 1280 };
    for (int i = 0; i < int(sizeof(widths) / sizeof(widths[0])); ++i) {
        const double page = widths[i];
        const double max = MessageModel::maxBubbleWidth(page);
        QVERIFY(max >= MessageModel::kMinBubble && max <= MessageModel::kMaxBubble);
        // Свой и чужой без аватарки: 12 и 48 по краям.
        QCOMPARE(MessageModel::bubbleWidth(max, false), max);
        QVERIFY2(max + MessageModel::kSideMargin + MessageModel::kFarMargin <= page, qPrintable(QString::number(page)));
        // Чужой в группе: колонка 52, 4 до пузыря, 48 справа.
        const double other = MessageModel::bubbleWidth(max, true);
        QVERIFY2(other + MessageModel::kAvatarColumn + MessageModel::kAvatarGap + MessageModel::kFarMargin <= page,
                 qPrintable(QString::number(page)));
        QCOMPARE(max - other, double(MessageModel::kAvatarIndent));
    }
    // Телефон 8.1 в 400 точек: место под пузырь - 296, пузырь - 276, фото -
    // 256 + 20 полей (было 300 + 20 в 296 - обрезано на 24).
    QCOMPARE(MessageModel::maxBubbleWidth(400), 320.0);
    QCOMPARE(MessageModel::bubbleWidth(320, true), 276.0);
    QCOMPARE(MessageModel::maxBubbleWidth(200), 240.0);     // не уже 240
    QCOMPARE(MessageModel::maxBubbleWidth(2000), 520.0);    // не шире 520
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
    // Ревью: отказ без записи в очереди (463 прежнего ядра) - снова не
    // отправить; resendable ядра - можно.
    QVERIFY(!m.at(1).resendable);
    QVERIFY(!m.at(1).canResend());
    refused.insert(QStringLiteral("resendable"), true);
    QVERIFY(MessageRow::fromJson(refused).canResend());
    MessageRow again = MessageRow::fromJson(refused);
    refused.insert(QStringLiteral("status"), 1);            // снова в очереди: флага у ядра нет
    refused.remove(QStringLiteral("resendable"));
    refused.remove(QStringLiteral("sendError"));
    again.update(refused);
    QVERIFY(!again.resendable);
    QVERIFY(!again.canResend());
    // Строка пузыря по sendError ядра этапа «действия».
    QCOMPARE(text::sendFailedText(QStringLiteral("463")), QStringLiteral("не отправлено (463)"));
    QCOMPARE(text::sendFailedText(QString()), QStringLiteral("не отправлено"));
    QCOMPARE(text::sendFailedText(QStringLiteral("file")), QStringLiteral("не отправлено: файла больше нет"));
    QCOMPARE(text::sendFailedText(QStringLiteral("cancelled")), QStringLiteral("отправка отменена"));
    // Ревью: "error" ядра (отказ без кода) - без английского слова.
    QCOMPARE(text::sendFailedText(QStringLiteral("error")), QStringLiteral("не отправлено"));
    // Ответы wa_resend - по-русски, где известны; прочее - как есть.
    QCOMPARE(text::resendFailedText(QStringLiteral("nothing to send again: the message is not in the outbox")),
             QStringLiteral("Это сообщение уже нельзя отправить снова."));
    QCOMPARE(text::resendFailedText(QStringLiteral("not a failed message of ours")),
             QStringLiteral("Сообщение уже отправляется."));
    QCOMPARE(text::resendFailedText(QStringLiteral("store: disk full")), QStringLiteral("store: disk full"));
    // Удалённое у всех и служебное - не «неотправленное».
    QJsonObject gone = msg(QStringLiteral("G"), 300, true);
    gone.insert(QStringLiteral("status"), 0);
    gone.insert(QStringLiteral("kind"), QStringLiteral("deleted"));
    QVERIFY(!MessageRow::fromJson(gone).sendFailed());
}

QTEST_GUILESS_MAIN(TestMessageModel)
#include "tst_messagemodel.moc"

// ----- ui2: ход передачи вложения -----

void TestMessageModel::transferProgressRole()
{
    // Событие progress ядра: роль progress 0…1, version тот же (пузырь
    // двигает полосу на месте); готово (done == total) и остановилась
    // (done -1) - полосы нет.
    MessageModel m;
    ListMirror mirror(&m, MessageModel::IdRole);
    m.reset(newestFirst(QList<QJsonObject>() << photo(QStringLiteral("P"), 200, QString())
                                             << msg(QStringLiteral("T"), 300)));
    const int version = m.at(0).version;
    QCOMPARE(m.data(m.index(0), MessageModel::ProgressRole).toDouble(), -1.0);
    QVERIFY(m.transfersOf(QStringLiteral("P")).isEmpty());
    QSignalSpy data(&m, SIGNAL(dataChanged(QModelIndex,QModelIndex,QVector<int>)));
    m.setProgress(QStringLiteral("P"), 30000, 120000);
    QCOMPARE(m.data(m.index(0), MessageModel::ProgressRole).toDouble(), 0.25);
    QVERIFY(m.at(0).transferring());
    QCOMPARE(m.transfersOf(QStringLiteral("P")), QStringList() << QStringLiteral("P"));
    QCOMPARE(mirror.verify(), QString());
    // То же ещё раз - ни сигнала.
    const int signals_ = data.count();
    m.setProgress(QStringLiteral("P"), 30000, 120000);
    QCOMPARE(data.count(), signals_);
    m.setProgress(QStringLiteral("P"), 90000, 120000);
    QCOMPARE(m.data(m.index(0), MessageModel::ProgressRole).toDouble(), 0.75);
    m.setProgress(QStringLiteral("P"), 120000, 120000);     // готово
    QCOMPARE(m.data(m.index(0), MessageModel::ProgressRole).toDouble(), -1.0);
    QVERIFY(!m.at(0).transferring());
    m.setProgress(QStringLiteral("P"), 1000, 120000);
    m.setProgress(QStringLiteral("P"), -1, 120000);         // остановилась
    QCOMPARE(m.data(m.index(0), MessageModel::ProgressRole).toDouble(), -1.0);
    QCOMPARE(m.at(0).version, version);
    for (int i = 0; i < data.size(); ++i) {
        const QVector<int> roles = data.at(i).at(2).value<QVector<int> >();
        QVERIFY(!roles.contains(MessageModel::VersionRole));
        QVERIFY(roles.contains(MessageModel::ProgressRole));
    }
    // Новые данные ядра полосу не снимают; скачанный файл - снимает.
    m.setProgress(QStringLiteral("P"), 1000, 120000);
    QJsonObject again = photo(QStringLiteral("P"), 200, QString());
    again.insert(QStringLiteral("text"), QStringLiteral("подпись"));
    m.update(again);
    QVERIFY(m.at(0).transferring());
    m.setMediaPath(QStringLiteral("P"), QStringLiteral("C:\\x\\p.jpg"));
    QVERIFY(!m.at(0).transferring());
    QCOMPARE(mirror.verify(), QString());
    // Своё: выгрузка идёт, пока «ещё не ушло» (status 1); сервер принял - нет.
    QJsonObject own = photo(QStringLiteral("O"), 400, QString(), true);
    own.insert(QStringLiteral("status"), 1);
    m.upsert(own);
    m.setProgress(QStringLiteral("O"), 10, 100);
    QVERIFY(m.find(QStringLiteral("O"))->transferring());
    own.insert(QStringLiteral("status"), 2);
    m.upsert(own);
    QVERIFY(!m.find(QStringLiteral("O"))->transferring());
    QCOMPARE(m.data(m.index(m.indexOf(QStringLiteral("O"))), MessageModel::ProgressRole).toDouble(), -1.0);
    // Своё, пришедшее с телефона (уже не «ещё не ушло»), качается: квитанции
    // загрузку не прерывают.
    QJsonObject phone = photo(QStringLiteral("F"), 500, QString(), true);
    phone.insert(QStringLiteral("status"), 3);
    m.upsert(phone);
    m.setProgress(QStringLiteral("F"), 10, 100);
    phone.insert(QStringLiteral("status"), 4);
    m.upsert(phone);
    QVERIFY(m.find(QStringLiteral("F"))->transferring());
    // Неизвестное сообщение - ничего.
    m.setProgress(QStringLiteral("NOPE"), 1, 2);
    QCOMPARE(mirror.verify(), QString());
}

void TestMessageModel::albumProgressInLead()
{
    // Альбом рисует первая строка: её роль progress - все его передачи
    // вместе; «✕» на ней останавливает каждую.
    MessageModel m;
    ListMirror mirror(&m, MessageModel::IdRole);
    const qint64 t = 1727280000;
    m.reset(newestFirst(QList<QJsonObject>() << photo(QStringLiteral("P1"), t + 1, QStringLiteral("ALB"))
                                             << photo(QStringLiteral("P2"), t + 2, QStringLiteral("ALB"))
                                             << photo(QStringLiteral("P3"), t + 3, QStringLiteral("ALB"))));
    QVERIFY(m.at(0).albumLead());
    m.setProgress(QStringLiteral("P2"), 50, 100);
    QCOMPARE(mirror.verify(), QString());
    QCOMPARE(m.data(m.index(0), MessageModel::ProgressRole).toDouble(), 0.5);
    m.setProgress(QStringLiteral("P3"), 0, 100);
    QCOMPARE(m.data(m.index(0), MessageModel::ProgressRole).toDouble(), 0.25);
    QCOMPARE(m.transfersOf(QStringLiteral("P1")), QStringList() << QStringLiteral("P2") << QStringLiteral("P3"));
    QCOMPARE(mirror.verify(), QString());
    m.setProgress(QStringLiteral("P2"), 100, 100);
    m.setProgress(QStringLiteral("P3"), -1, 100);
    QCOMPARE(m.data(m.index(0), MessageModel::ProgressRole).toDouble(), -1.0);
    QVERIFY(m.transfersOf(QStringLiteral("P1")).isEmpty());
    QCOMPARE(mirror.verify(), QString());

    // Ревью ui2: и те фото альбома, что ещё ждут очереди загрузок (busy, хода
    // нет), - иначе одно «✕» останавливало бы только идущие.
    m.setProgress(QStringLiteral("P2"), 10, 100);
    m.setBusy(QStringLiteral("P3"), true);
    QCOMPARE(m.transfersOf(QStringLiteral("P1")), QStringList() << QStringLiteral("P2") << QStringLiteral("P3"));
    m.setBusy(QStringLiteral("P1"), true);
    QCOMPARE(m.transfersOf(QStringLiteral("P1")),
             QStringList() << QStringLiteral("P1") << QStringLiteral("P2") << QStringLiteral("P3"));
    QCOMPARE(m.data(m.index(0), MessageModel::ProgressRole).toDouble(), 0.1);     // ход - только идущих
    m.setBusy(QStringLiteral("P1"), false);
    m.setBusy(QStringLiteral("P3"), false);
    m.setProgress(QStringLiteral("P2"), -1, 100);
    QVERIFY(m.transfersOf(QStringLiteral("P1")).isEmpty());
    QCOMPARE(mirror.verify(), QString());
}
