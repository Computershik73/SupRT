// client/chatlistmodel: список чатов главной страницы глазами XAML.
//
// Каждая проверка смотрит через ListMirror (support/listmirror.h) - копию
// списка, которая живёт только сигналами модели, как ListView за мостом. Так
// проверяется не только «что в data()», но и «что увидел бы экран»:
//   - rowsMoved и layoutChanged не выходят никогда (мост сбросил бы список);
//   - ни одна вставка или удаление не бывает в 24 строки и больше, кроме
//     честного сброса (первое заполнение, большая перестановка);
//   - строки, чьё место среди соседей не менялось, не вынимаются и не
//     вставляются заново (не мигают);
//   - dataChanged называет все роли, которые поменялись (иначе на экране
//     осталось бы старое).
//
// Тексты ролей - как у ChatItem C#-приложения (превью, галочки, «Иван: »,
// «Сообщение удалено», «печатает…»).

#include <QtTest/QtTest>

#include <algorithm>
#include <random>

#include "avatarcache.h"
#include "chatlistmodel.h"
#include "support/listmirror.h"
#include "support/testutil.h"
#include "text/names.h"
#include "wa/waclient.h"

using namespace wa;
using testutil::Chat;

class TestChatListModel : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void init();
    void cleanup();

    void fromJson();
    void roles();
    void previewText();
    void muted();

    void initialFillIsReset();
    void reloadSameChangesNothing();
    void reloadUpdatesInPlace();
    void movedUpIsRemoveInsert();
    void movedDownIsRemoveInsert();
    void addAndDrop();
    void bigPermutationIsOneReset();
    void manySmallChangesStayIncremental();
    void dropAll();
    void mergeRandom();
    void mergeKeepsTyping();

    void upsertNew();
    void upsertInPlace();
    void upsertToTop();
    void upsertUnpin();
    void upsertKeepsTyping();
    void removeChat();
    void typing();
    void unread();
    void unreadUnmuted();
    void countSignal();
    void avatarChanged();

private:
    void load(const QVector<ChatRow> &rows);
    void checkMirror();

    WaClient *client_;
    AvatarCache *avatars_;
    ChatListModel *model_;
    ListMirror *mirror_;
};

namespace {

const qint64 kBase = 1727280000;

QString jid(int i)
{
    return QStringLiteral("7900%1@s.whatsapp.net").arg(i, 7, 10, QLatin1Char('0'));
}

ChatRow row(int i, qint64 ts)
{
    return ChatRow::fromJson(Chat(jid(i), QStringLiteral("Чат %1").arg(i), ts));
}

// n чатов, свежие сверху: 0 - самый новый.
QVector<ChatRow> rows(int n)
{
    QVector<ChatRow> out;
    for (int i = 0; i < n; ++i)
        out.append(row(i, kBase - i * 60));
    return out;
}

QStringList jids(const QVector<ChatRow> &list)
{
    QStringList out;
    for (int i = 0; i < list.size(); ++i)
        out.append(list.at(i).jid);
    return out;
}

// Длина наибольшей возрастающей подпоследовательности - столько строк может
// остаться на месте при переходе от old к fresh.
int stayCount(const QStringList &old, const QStringList &fresh)
{
    QVector<int> seq;
    for (int i = 0; i < old.size(); ++i) {
        const int at = fresh.indexOf(old.at(i));
        if (at >= 0)
            seq.append(at);
    }
    QVector<int> tails;
    for (int i = 0; i < seq.size(); ++i) {
        QVector<int>::iterator it = std::lower_bound(tails.begin(), tails.end(), seq.at(i));
        if (it == tails.end())
            tails.append(seq.at(i));
        else
            *it = seq.at(i);
    }
    return tails.size();
}

} // namespace

void TestChatListModel::init()
{
    qRegisterMetaType<QVector<int> >("QVector<int>");
    client_ = new WaClient;
    avatars_ = new AvatarCache(client_);
    model_ = new ChatListModel(avatars_);
    mirror_ = new ListMirror(model_, ChatListModel::JidRole);
}

void TestChatListModel::cleanup()
{
    delete mirror_;
    delete model_;
    delete avatars_;
    delete client_;
}

void TestChatListModel::load(const QVector<ChatRow> &list)
{
    model_->merge(list);
    mirror_->clearStats();
}

void TestChatListModel::checkMirror()
{
    const QString problem = mirror_->verify();
    QVERIFY2(problem.isEmpty(), qPrintable(problem));
    QCOMPARE(mirror_->stats().moves, 0);
    QCOMPARE(mirror_->stats().layouts, 0);
    QCOMPARE(mirror_->stats().bulk, 0);
    QVERIFY(mirror_->stats().maxBlock < int(ListMirror::kBulkChangeThreshold));
}

void TestChatListModel::fromJson()
{
    ChatRow deleted = ChatRow::fromJson(Chat(jid(1), QStringLiteral("Анна"), kBase).kind(QStringLiteral("deleted"))
                                            .preview(QStringLiteral("что-то")));
    QCOMPARE(deleted.preview, QStringLiteral("Сообщение удалено"));
    ChatRow system = ChatRow::fromJson(Chat(jid(2), QStringLiteral("Группа"), kBase).group()
                                           .kind(QStringLiteral("system")).preview(QStringLiteral("x")));
    QCOMPARE(system.preview, QString());
    ChatRow unsupported = ChatRow::fromJson(Chat(jid(3), QStringLiteral("Б"), kBase).kind(QStringLiteral("unsupported")));
    QCOMPARE(unsupported.preview, QStringLiteral("Сообщение"));
    ChatRow multiline = ChatRow::fromJson(Chat(jid(4), QStringLiteral("В"), kBase)
                                              .preview(QStringLiteral("Встречаемся\nв семь")));
    QCOMPARE(multiline.preview, QStringLiteral("Встречаемся в семь"));
    QCOMPARE(text::Names::get(jid(1)), QStringLiteral("Анна"));       // имя запомнено

    ChatRow full = ChatRow::fromJson(Chat(jid(5), QStringLiteral("Г"), kBase).unread(3).pinned().archived()
                                         .mutedUntil(-1).fromMe(4).readOnly());
    QCOMPARE(full.unread, 3);
    QVERIFY(full.pinned);
    QVERIFY(full.archived);
    QCOMPARE(full.mutedUntil, qint64(-1));
    QVERIFY(full.lastFromMe);
    QCOMPARE(full.lastStatus, 4);
    QVERIFY(full.readOnly);
    QCOMPARE(full.ts, kBase);

    ChatRow empty = ChatRow::fromJson(QJsonObject());
    QVERIFY(empty.jid.isEmpty());
    QCOMPARE(empty.ts, qint64(0));
}

void TestChatListModel::roles()
{
    const QHash<int, QByteArray> names = model_->roleNames();
    QCOMPARE(names.value(ChatListModel::JidRole), QByteArray("jid"));
    QCOMPARE(names.value(ChatListModel::TitleRole), QByteArray("title"));
    QCOMPARE(names.value(ChatListModel::TitleOpacityRole), QByteArray("titleOpacity"));
    QCOMPARE(names.value(ChatListModel::TimeRole), QByteArray("time"));
    QCOMPARE(names.value(ChatListModel::PreviewTextRole), QByteArray("previewText"));
    QCOMPARE(names.value(ChatListModel::PreviewUnreadRole), QByteArray("previewUnread"));
    QCOMPARE(names.value(ChatListModel::PreviewOpacityRole), QByteArray("previewOpacity"));
    QCOMPARE(names.value(ChatListModel::UnreadTextRole), QByteArray("unreadText"));
    QCOMPARE(names.value(ChatListModel::PinnedGlyphRole), QByteArray("pinnedGlyph"));
    QCOMPARE(names.value(ChatListModel::MutedGlyphRole), QByteArray("mutedGlyph"));
    QCOMPARE(names.value(ChatListModel::PlaceholderRole), QByteArray("placeholder"));
    QCOMPARE(names.value(ChatListModel::AvatarRole), QByteArray("avatar"));
    QCOMPARE(names.value(ChatListModel::UnreadOpacityRole), QByteArray("unreadOpacity"));     // ui1
    QCOMPARE(names.size(), 13);

    const QDate today = QDate::currentDate();
    QVector<ChatRow> list;
    list << ChatRow::fromJson(Chat(jid(1), QStringLiteral("Группа"), testutil::localSecs(today, 14, 25))
                                  .group().pinned().unread(2))
         << ChatRow::fromJson(Chat(jid(2), QStringLiteral("Анна"), testutil::localSecs(today.addDays(-1), 9, 0))
                                  .unread(-1).mutedUntil(-1));
    load(list);
    const QModelIndex a = model_->index(0);
    const QModelIndex b = model_->index(1);
    QCOMPARE(model_->data(a, Qt::DisplayRole).toString(), QStringLiteral("Группа"));   // имя строки для диктора
    QCOMPARE(model_->data(a, ChatListModel::JidRole).toString(), jid(1));
    QCOMPARE(model_->data(a, ChatListModel::TimeRole).toString(), QStringLiteral("14:25"));
    QCOMPARE(model_->data(b, ChatListModel::TimeRole).toString(), QStringLiteral("вчера"));
    QCOMPARE(model_->data(a, ChatListModel::UnreadTextRole).toString(), QStringLiteral("2"));
    QCOMPARE(model_->data(b, ChatListModel::UnreadTextRole).toString(), QString());     // -1: метка без числа
    QCOMPARE(model_->data(a, ChatListModel::PreviewUnreadRole).toBool(), true);
    QCOMPARE(model_->data(b, ChatListModel::PreviewUnreadRole).toBool(), true);
    QCOMPARE(model_->data(a, ChatListModel::PreviewOpacityRole).toDouble(), 1.0);
    QCOMPARE(model_->data(a, ChatListModel::PinnedGlyphRole).toString(), QString(QChar(0xE141)));
    QCOMPARE(model_->data(b, ChatListModel::PinnedGlyphRole).toString(), QString());
    QCOMPARE(model_->data(a, ChatListModel::MutedGlyphRole).toString(), QString());
    QCOMPARE(model_->data(b, ChatListModel::MutedGlyphRole).toString(), QString(QChar(0xE198)));
    QCOMPARE(model_->data(a, ChatListModel::TitleOpacityRole).toDouble(), 1.0);
    QCOMPARE(model_->data(b, ChatListModel::TitleOpacityRole).toDouble(), 0.6);
    // ui1 (Sup chatlistview): счётчик заглушённого - вполовину.
    QCOMPARE(model_->data(a, ChatListModel::UnreadOpacityRole).toDouble(), 1.0);
    QCOMPARE(model_->data(b, ChatListModel::UnreadOpacityRole).toDouble(), 0.5);
    QCOMPARE(model_->data(a, ChatListModel::PlaceholderRole).toString(), QString(QChar(0xE125)));   // группа
    QCOMPARE(model_->data(b, ChatListModel::PlaceholderRole).toString(), QString(QChar(0xE13D)));   // человек
    QCOMPARE(model_->data(a, ChatListModel::AvatarRole).toString(), QString());   // пока неизвестна
    QVERIFY(!model_->data(model_->index(5), ChatListModel::TitleRole).isValid());
    QVERIFY(!model_->data(a, Qt::UserRole + 100).isValid());
    QCOMPARE(model_->rowCount(a), 0);                     // плоский список
    QCOMPARE(model_->jidAt(1), jid(2));
    QCOMPARE(model_->jidAt(7), QString());

    ChatRow read = list.at(0);
    read.unread = 0;
    model_->upsert(read);
    QCOMPARE(model_->data(a, ChatListModel::PreviewUnreadRole).toBool(), false);
    QCOMPARE(model_->data(a, ChatListModel::PreviewOpacityRole).toDouble(), 0.6);
    checkMirror();
}

void TestChatListModel::previewText()
{
    QVector<ChatRow> list;
    list << ChatRow::fromJson(Chat(jid(1), QStringLiteral("Анна"), kBase).preview(QStringLiteral("Хорошо, до завтра")).fromMe(4))
         << ChatRow::fromJson(Chat(jid(2), QStringLiteral("Группа"), kBase - 1).group()
                                  .preview(QStringLiteral("Встречаемся в семь")).sender(QStringLiteral("Иван")))
         << ChatRow::fromJson(Chat(jid(3), QStringLiteral("Группа 2"), kBase - 2).group()
                                  .preview(QStringLiteral("моё")).sender(QStringLiteral("Вы")).fromMe(2))
         << ChatRow::fromJson(Chat(jid(4), QStringLiteral("Группа 3"), kBase - 3).group().fromMe(3)
                                  .kind(QStringLiteral("system")).preview(QStringLiteral("x")))
         << ChatRow::fromJson(Chat(jid(5), QStringLiteral("Борис"), kBase - 4).preview(QStringLiteral("привет")))
         << ChatRow::fromJson(Chat(jid(6), QStringLiteral("Вера"), kBase - 5).fromMe(0).preview(QStringLiteral("не ушло")))
         << ChatRow::fromJson(Chat(jid(7), QStringLiteral("Глеб"), kBase - 6).fromMe(1).preview(QStringLiteral("ждёт")))
         << ChatRow::fromJson(Chat(jid(8), QStringLiteral("Дина"), kBase - 7).fromMe(3).kind(QStringLiteral("deleted")))
         << ChatRow::fromJson(Chat(jid(9), QStringLiteral("Егор"), kBase - 8).group().sender(QStringLiteral("Иван")));
    load(list);
    const QString ticks2 = QString(2, QChar(0x2713));
    const int role = ChatListModel::PreviewTextRole;
    QCOMPARE(model_->data(model_->index(0), role).toString(), ticks2 + QStringLiteral(" Хорошо, до завтра"));
    QCOMPARE(model_->data(model_->index(1), role).toString(), QStringLiteral("Иван: Встречаемся в семь"));
    QCOMPARE(model_->data(model_->index(2), role).toString(), QString(QChar(0x2713)) + QStringLiteral(" моё"));
    QCOMPARE(model_->data(model_->index(3), role).toString(), QString());       // служебное - пусто
    QCOMPARE(model_->data(model_->index(4), role).toString(), QStringLiteral("привет"));
    QCOMPARE(model_->data(model_->index(5), role).toString(), QStringLiteral("! не ушло"));
    QCOMPARE(model_->data(model_->index(6), role).toString(), QString(QChar(0x25F7)) + QStringLiteral(" ждёт"));
    QCOMPARE(model_->data(model_->index(7), role).toString(), ticks2 + QStringLiteral(" Сообщение удалено"));
    QCOMPARE(model_->data(model_->index(8), role).toString(), QString());       // без превью - и без «Иван: »

    model_->setTyping(jid(1), QStringLiteral("печатает…"));
    QCOMPARE(model_->data(model_->index(0), role).toString(), QStringLiteral("печатает…"));   // без галочек
    model_->setTyping(jid(2), QStringLiteral("Иван печатает…"));
    QCOMPARE(model_->data(model_->index(1), role).toString(), QStringLiteral("Иван печатает…"));
    model_->setTyping(jid(1), QString());
    QCOMPARE(model_->data(model_->index(0), role).toString(), ticks2 + QStringLiteral(" Хорошо, до завтра"));
    checkMirror();
}

void TestChatListModel::muted()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    ChatRow r = row(1, kBase);
    QVERIFY(!r.muted());
    r.mutedUntil = -1;
    QVERIFY(r.muted());                  // навсегда
    r.mutedUntil = now + 3600 * 1000;
    QVERIFY(r.muted());
    r.mutedUntil = now - 1000;
    QVERIFY(!r.muted());                 // срок вышел
}

void TestChatListModel::initialFillIsReset()
{
    // Первое заполнение - честный сброс (и одна вставка 30 строк была бы им же).
    QSignalSpy count(model_, SIGNAL(countChanged()));
    model_->merge(rows(30));
    QCOMPARE(model_->count(), 30);
    QCOMPARE(count.count(), 1);
    QCOMPARE(mirror_->stats().resets, 1);
    QCOMPARE(mirror_->stats().inserts, 0);
    QCOMPARE(mirror_->stats().moves, 0);
    QCOMPARE(mirror_->stats().layouts, 0);
    QCOMPARE(mirror_->keys(), jids(rows(30)));
    QVERIFY(mirror_->verify().isEmpty());
}

void TestChatListModel::reloadSameChangesNothing()
{
    load(rows(30));
    model_->merge(rows(30));
    checkMirror();
    QCOMPARE(mirror_->stats().inserts, 0);
    QCOMPARE(mirror_->stats().removes, 0);
    QCOMPARE(mirror_->stats().resets, 0);
    QCOMPARE(mirror_->stats().dataChanges, 0);      // ничего не поменялось - ни одного сигнала
}

void TestChatListModel::reloadUpdatesInPlace()
{
    load(rows(30));
    QVector<ChatRow> fresh = rows(30);
    fresh[3].unread = 5;
    fresh[7].preview = QStringLiteral("новое");
    fresh[9].title = QStringLiteral("Переименован");
    const QHash<QString, int> before = mirror_->serials();
    model_->merge(fresh);
    checkMirror();
    QCOMPARE(mirror_->stats().inserts, 0);
    QCOMPARE(mirror_->stats().removes, 0);
    QCOMPARE(mirror_->stats().resets, 0);
    QCOMPARE(mirror_->stats().dataChanges, 3);
    QVERIFY(mirror_->reinsertedSince(before).isEmpty());
    QCOMPARE(mirror_->value(9, "title").toString(), QStringLiteral("Переименован"));
    QCOMPARE(mirror_->value(3, "unreadText").toString(), QStringLiteral("5"));
}

void TestChatListModel::movedUpIsRemoveInsert()
{
    // Новое сообщение в чате 20: он наверх, остальные - на местах.
    load(rows(30));
    QVector<ChatRow> fresh = rows(30);
    ChatRow moved = fresh.takeAt(20);
    moved.ts = kBase + 100;
    fresh.prepend(moved);
    const QHash<QString, int> before = mirror_->serials();
    model_->merge(fresh);
    checkMirror();
    QCOMPARE(mirror_->keys(), jids(fresh));
    QCOMPARE(mirror_->stats().resets, 0);
    QCOMPARE(mirror_->stats().removes, 1);
    QCOMPARE(mirror_->stats().inserts, 1);
    QCOMPARE(mirror_->reinsertedSince(before), QStringList() << jid(20));
}

void TestChatListModel::movedDownIsRemoveInsert()
{
    // Чат 0 открепили на другом устройстве: при перечитывании он уходит на
    // 15-е место. Сдвинулся один - остальные 15 выше него не должны
    // вынимать и вставлять заново (мигание; 30 правок - уже сброс списка).
    load(rows(30));
    QVector<ChatRow> fresh = rows(30);
    ChatRow moved = fresh.takeAt(0);
    fresh.insert(15, moved);
    const QHash<QString, int> before = mirror_->serials();
    model_->merge(fresh);
    checkMirror();
    QCOMPARE(mirror_->keys(), jids(fresh));
    QCOMPARE(mirror_->stats().resets, 0);
    QCOMPARE(mirror_->stats().removes, 1);
    QCOMPARE(mirror_->stats().inserts, 1);
    QCOMPARE(mirror_->reinsertedSince(before), QStringList() << jid(0));
}

void TestChatListModel::addAndDrop()
{
    load(rows(10));
    QVector<ChatRow> fresh = rows(10);
    fresh.remove(4);                         // удалён на телефоне
    fresh.remove(7);
    fresh.prepend(row(100, kBase + 50));     // новый чат
    fresh.insert(5, row(101, kBase - 4 * 60 - 1));
    model_->merge(fresh);
    checkMirror();
    QCOMPARE(mirror_->keys(), jids(fresh));
    QCOMPARE(mirror_->stats().removes, 2);
    QCOMPARE(mirror_->stats().inserts, 2);
    QCOMPARE(mirror_->stats().resets, 0);
}

void TestChatListModel::bigPermutationIsOneReset()
{
    // Список перевернулся: правок 24 и больше - мост сбросил бы его на первой
    // же пачке, поэтому сразу один честный сброс, без потока мелких сигналов.
    load(rows(30));
    QVector<ChatRow> fresh = rows(30);
    std::reverse(fresh.begin(), fresh.end());
    model_->merge(fresh);
    QCOMPARE(mirror_->stats().resets, 1);
    QCOMPARE(mirror_->stats().inserts, 0);
    QCOMPARE(mirror_->stats().removes, 0);
    QCOMPARE(mirror_->stats().moves, 0);
    QCOMPARE(mirror_->stats().layouts, 0);
    QCOMPARE(mirror_->keys(), jids(fresh));
    QVERIFY(mirror_->verify().isEmpty());
}

void TestChatListModel::manySmallChangesStayIncremental()
{
    // 11 чатов поднялись наверх (22 правки) - ещё по одной строке, без сброса.
    load(rows(40));
    QVector<ChatRow> fresh = rows(40);
    QVector<ChatRow> up;
    for (int i = 0; i < 11; ++i) {
        ChatRow r = fresh.takeLast();
        r.ts = kBase + 1000 + i;
        up.prepend(r);
    }
    fresh = up + fresh;
    model_->merge(fresh);
    checkMirror();
    QCOMPARE(mirror_->keys(), jids(fresh));
    QCOMPARE(mirror_->stats().resets, 0);
    QCOMPARE(mirror_->stats().inserts, 11);
    QCOMPARE(mirror_->stats().removes, 11);
}

void TestChatListModel::dropAll()
{
    load(rows(10));
    QSignalSpy count(model_, SIGNAL(countChanged()));
    model_->merge(QVector<ChatRow>());      // поиск ничего не нашёл
    checkMirror();
    QCOMPARE(model_->count(), 0);
    QCOMPARE(mirror_->stats().removes, 10);
    QVERIFY(count.count() >= 1);

    load(rows(30));
    model_->merge(QVector<ChatRow>());      // 30 удалений - сброс
    QCOMPARE(mirror_->stats().resets, 1);
    QCOMPARE(model_->count(), 0);
    QVERIFY(mirror_->verify().isEmpty());
}

void TestChatListModel::mergeRandom()
{
    // Случайные перечитывания: удалённые, новые, поднявшиеся и опустившиеся
    // чаты. Каждый раз - итог ровно как у ядра, без перемещений и больших
    // блоков; без сброса - вынуты и вставлены заново только те строки, без
    // которых порядок не сложить (всё, кроме наибольшей возрастающей цепочки).
    std::mt19937 random(20261009u);
    int nextId = 1000;
    QVector<ChatRow> current = rows(25);
    load(current);
    int incremental = 0;
    for (int round = 0; round < 300; ++round) {
        QVector<ChatRow> fresh = current;
        const int drops = std::uniform_int_distribution<int>(0, 2)(random);
        for (int i = 0; i < drops && !fresh.isEmpty(); ++i)
            fresh.remove(std::uniform_int_distribution<int>(0, fresh.size() - 1)(random));
        const int adds = std::uniform_int_distribution<int>(0, 2)(random);
        for (int i = 0; i < adds; ++i)
            fresh.insert(std::uniform_int_distribution<int>(0, fresh.size())(random), row(nextId++, kBase));
        const int moves = std::uniform_int_distribution<int>(0, round % 7 == 0 ? 12 : 3)(random);
        for (int i = 0; i < moves && fresh.size() > 1; ++i) {
            const ChatRow r = fresh.takeAt(std::uniform_int_distribution<int>(0, fresh.size() - 1)(random));
            fresh.insert(std::uniform_int_distribution<int>(0, fresh.size())(random), r);
        }
        if (round % 5 == 0 && !fresh.isEmpty())
            fresh[std::uniform_int_distribution<int>(0, fresh.size() - 1)(random)].unread = round;

        const QStringList oldKeys = mirror_->keys();
        const QHash<QString, int> before = mirror_->serials();
        mirror_->clearStats();
        model_->merge(fresh);

        const QString problem = mirror_->verify();
        QVERIFY2(problem.isEmpty(), qPrintable(QStringLiteral("round %1: %2").arg(round).arg(problem)));
        QCOMPARE(mirror_->keys(), jids(fresh));
        QCOMPARE(mirror_->stats().moves, 0);
        QCOMPARE(mirror_->stats().layouts, 0);
        QCOMPARE(mirror_->stats().bulk, 0);
        if (mirror_->stats().resets == 0) {
            ++incremental;
            int survivors = 0;
            for (int i = 0; i < oldKeys.size(); ++i) {
                if (jids(fresh).contains(oldKeys.at(i)))
                    ++survivors;
            }
            const int expected = survivors - stayCount(oldKeys, jids(fresh));
            QVERIFY2(mirror_->reinsertedSince(before).size() == expected,
                     qPrintable(QStringLiteral("round %1: reinserted %2, needed %3")
                                    .arg(round).arg(mirror_->reinsertedSince(before).size()).arg(expected)));
            QVERIFY(mirror_->stats().inserts + mirror_->stats().removes < int(ChatListModel::kBulkChangeThreshold));
        } else {
            QCOMPARE(mirror_->stats().resets, 1);
            QCOMPARE(mirror_->stats().inserts + mirror_->stats().removes, 0);
        }
        current = fresh;
    }
    QVERIFY(incremental > 200);
}

void TestChatListModel::mergeKeepsTyping()
{
    load(rows(5));
    model_->setTyping(jid(2), QStringLiteral("печатает…"));
    QVector<ChatRow> fresh = rows(5);
    fresh[2].ts = kBase + 10;
    std::rotate(fresh.begin(), fresh.begin() + 2, fresh.begin() + 3);
    model_->merge(fresh);
    checkMirror();
    QCOMPARE(model_->jidAt(0), jid(2));
    QCOMPARE(model_->find(jid(2))->typing, QStringLiteral("печатает…"));
    QCOMPARE(model_->data(model_->index(0), ChatListModel::PreviewTextRole).toString(), QStringLiteral("печатает…"));
}

void TestChatListModel::upsertNew()
{
    QVector<ChatRow> list;
    list << ChatRow::fromJson(Chat(jid(1), QStringLiteral("Закреплён"), kBase - 1000).pinned())
         << row(2, kBase) << row(3, kBase - 100) << row(4, kBase - 200);
    load(list);
    model_->upsert(row(5, kBase - 150));                  // между 3 и 4
    model_->upsert(row(6, kBase + 10));                   // сразу под закреплённым
    model_->upsert(row(7, kBase - 100));                  // равное время - после старого
    model_->upsert(ChatRow::fromJson(Chat(jid(8), QStringLiteral("Ещё закреп"), kBase - 5000).pinned()));
    checkMirror();
    QCOMPARE(mirror_->keys(), QStringList() << jid(1) << jid(8) << jid(6) << jid(2) << jid(3) << jid(7) << jid(5) << jid(4));
    QCOMPARE(mirror_->stats().inserts, 4);
    QCOMPARE(mirror_->stats().removes, 0);
}

void TestChatListModel::upsertInPlace()
{
    load(rows(5));
    ChatRow r = rows(5).at(2);
    r.unread = 1;
    r.preview = QStringLiteral("ещё");
    model_->upsert(r);
    checkMirror();
    QCOMPARE(mirror_->stats().inserts, 0);
    QCOMPARE(mirror_->stats().removes, 0);
    QCOMPARE(mirror_->stats().dataChanges, 1);
    QCOMPARE(mirror_->value(2, "previewText").toString(), QStringLiteral("ещё"));
}

void TestChatListModel::upsertToTop()
{
    load(rows(30));
    ChatRow r = rows(30).at(25);
    r.ts = kBase + 60;
    const QHash<QString, int> before = mirror_->serials();
    model_->upsert(r);
    checkMirror();
    QCOMPARE(model_->jidAt(0), jid(25));
    QCOMPARE(mirror_->stats().removes, 1);
    QCOMPARE(mirror_->stats().inserts, 1);
    QCOMPARE(mirror_->stats().resets, 0);
    QCOMPARE(mirror_->reinsertedSince(before), QStringList() << jid(25));
}

void TestChatListModel::upsertUnpin()
{
    QVector<ChatRow> list = rows(6);
    list[4].pinned = true;
    std::rotate(list.begin(), list.begin() + 4, list.begin() + 5);   // закреплённый - первым
    load(list);
    QCOMPARE(model_->jidAt(0), jid(4));
    ChatRow r = list.at(0);
    r.pinned = false;
    model_->upsert(r);
    checkMirror();
    QCOMPARE(mirror_->keys(), QStringList() << jid(0) << jid(1) << jid(2) << jid(3) << jid(4) << jid(5));
    QCOMPARE(mirror_->value(4, "pinnedGlyph").toString(), QString());
}

void TestChatListModel::upsertKeepsTyping()
{
    load(rows(5));
    model_->setTyping(jid(3), QStringLiteral("записывает голосовое…"));
    ChatRow r = rows(5).at(3);
    r.ts = kBase + 5;                        // наверх: удаление и вставка
    model_->upsert(r);
    checkMirror();
    QCOMPARE(model_->jidAt(0), jid(3));
    QCOMPARE(model_->data(model_->index(0), ChatListModel::PreviewTextRole).toString(),
             QStringLiteral("записывает голосовое…"));
}

void TestChatListModel::removeChat()
{
    load(rows(5));
    model_->remove(jid(2));
    model_->remove(jid(99));                 // нет такого - ничего
    checkMirror();
    QCOMPARE(model_->count(), 4);
    QVERIFY(!model_->contains(jid(2)));
    QCOMPARE(model_->indexOf(jid(3)), 2);
    QVERIFY(model_->find(jid(99)) == nullptr);
    QCOMPARE(mirror_->stats().removes, 1);
}

void TestChatListModel::typing()
{
    load(rows(3));
    QSignalSpy changed(model_, SIGNAL(dataChanged(QModelIndex,QModelIndex,QVector<int>)));
    model_->setTyping(jid(1), QStringLiteral("печатает…"));
    QCOMPARE(changed.count(), 1);
    QCOMPARE(changed.at(0).at(2).value<QVector<int> >(), QVector<int>() << ChatListModel::PreviewTextRole);
    model_->setTyping(jid(1), QStringLiteral("печатает…"));   // то же - без сигнала
    model_->setTyping(jid(42), QStringLiteral("печатает…"));  // нет такого чата
    QCOMPARE(changed.count(), 1);
    checkMirror();
    QCOMPARE(mirror_->value(1, "previewText").toString(), QStringLiteral("печатает…"));
}

void TestChatListModel::unread()
{
    load(rows(3));
    model_->setUnread(jid(0), -1);           // «непрочитано» из меню
    checkMirror();
    QCOMPARE(mirror_->value(0, "previewUnread").toBool(), true);
    QCOMPARE(mirror_->value(0, "unreadText").toString(), QString());
    model_->setUnread(jid(0), 0);
    checkMirror();
    QCOMPARE(mirror_->value(0, "previewUnread").toBool(), false);
    QCOMPARE(mirror_->value(0, "previewOpacity").toDouble(), 0.6);
    model_->setUnread(jid(77), 3);           // нет такого - ничего
    QCOMPARE(mirror_->stats().inserts + mirror_->stats().removes, 0);
}

void TestChatListModel::unreadUnmuted()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QVector<ChatRow> list = rows(6);
    list[0].unread = 2;
    list[1].unread = -1;                     // метка без числа - тоже ждёт ответа
    list[2].unread = 4;
    list[2].mutedUntil = -1;                 // без звука - не в счёт
    list[3].unread = 1;
    list[3].mutedUntil = now + 3600 * 1000;
    list[4].unread = 7;
    list[4].mutedUntil = now - 1000;         // срок вышел - в счёт
    load(list);
    QCOMPARE(model_->unreadUnmuted(), 3);
}

void TestChatListModel::countSignal()
{
    QSignalSpy count(model_, SIGNAL(countChanged()));
    model_->upsert(row(1, kBase));
    model_->upsert(row(2, kBase - 1));
    QCOMPARE(count.count(), 2);
    ChatRow same = row(1, kBase);
    same.unread = 3;
    model_->upsert(same);                    // на месте - число строк то же
    QCOMPARE(count.count(), 2);
    model_->remove(jid(2));
    QCOMPARE(count.count(), 3);
    QCOMPARE(model_->count(), 1);
    QCOMPARE(model_->property("count").toInt(), 1);
}

void TestChatListModel::avatarChanged()
{
    load(rows(3));
    // Чтение роли avatar - запрос; ядра нет - ответ «не подключено» придёт
    // на поток окна, и аватарка останется пустой.
    QCOMPARE(model_->data(model_->index(1), ChatListModel::AvatarRole).toString(), QString());
    QTest::qWait(50);
    QSignalSpy changed(model_, SIGNAL(dataChanged(QModelIndex,QModelIndex,QVector<int>)));
    avatars_->forget(jid(1));                // событие avatar: спросить снова
    QCOMPARE(changed.count(), 1);
    QCOMPARE(changed.at(0).at(0).value<QModelIndex>().row(), 1);
    QCOMPARE(changed.at(0).at(2).value<QVector<int> >(), QVector<int>() << ChatListModel::AvatarRole);
    checkMirror();
}

QTEST_GUILESS_MAIN(TestChatListModel)
#include "tst_chatlistmodel.moc"
