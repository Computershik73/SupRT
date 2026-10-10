// Сведения о чате и о сообщении (ui1, перенос из Sup: ChatInfoPage
// groupInfo, MessageInfoPage) против поддельного ядра:
//   * client/chatinfoview - участники с аватарками: мы, владелец, админы,
//     названные, номера; имя - настоящее, номер - ниже; цифры LID - никогда
//     (ни номером участника, ни номером чата: «номер скрыт»); нажатие на
//     участника - чат с ним (не с собой); маленькая аватарка, пока большая
//     не пришла, и большая не сменяется маленькой; чат LID слит в номер -
//     сведения о нём, а не «чат удалён»; аватарки участников большой группы -
//     только первых kAvatarRows, и не начатые - прочь со страницей;
//   * client/messageinfoview - «прочитано (N)» / «доставлено (N)», время
//     квитанции «сегодня, 14:05» / «вчера» / дата, «прослушано», пусто -
//     «Пока никто не получил это сообщение.», квитанция - перечитать.
//   * ui2 (Sup ChatInfoPage, fetchProfile): «сведения» человека - сразу
//     сохранённые, потом свежие с WhatsApp с датой («изменено 12 марта
//     2026»), без связи - когда она появится; большая картинка - сразу
//     сохранённая (уже открывается на весь экран), потом свежая (тот же файл,
//     перекачан - выброшен из кэша картинок и поставлен заново; ревью: и
//     между открытиями страницы, и при смене аватарки без страницы); свежий
//     ответ «нет картинки» (убрана, скрыта) - сохранённая прочь, снова
//     маленькая; ошибка (нет сети) - сохранённая остаётся; номер для
//     звонка («+79001234567»; у группы и LID - нет; можно ли звонить - решает
//     страница); общие группы с названиями, нажатие - чат группы.

#include <QtTest/QtTest>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>

#include "avatarcache.h"
#include "chatinfoview.h"
#include "json/jsonread.h"
#include "log/log.h"
#include "membermodel.h"
#include "messageinfoview.h"
#include "session.h"
#include "support/fake.h"
#include "support/testutil.h"
#include "text/formats.h"
#include "text/names.h"
#include "wa/coreapi.h"
#include "wa/waclient.h"

using namespace wa;

namespace {

const char kGroup[] = "120363000000000001@g.us";
const char kMe[] = "79000000001@s.whatsapp.net";
const char kMeLid[] = "11111111111111@lid";

QString group()
{
    return QLatin1String(kGroup);
}

QJsonObject participant(const QString &jid, const QString &name, const QString &admin = QString())
{
    QJsonObject p;
    p.insert(QStringLiteral("jid"), jid);
    if (!name.isEmpty())
        p.insert(QStringLiteral("name"), name);
    if (!admin.isEmpty())
        p.insert(QStringLiteral("admin"), admin);
    return p;
}

MemberRow row(const QString &jid, const QString &name, const QString &role = QString())
{
    MemberRow r;
    r.jid = jid;
    r.name = name;
    r.role = role;
    return r;
}

QJsonObject receipt(const QString &jid, const QString &name, int status, qint64 ms)
{
    QJsonObject o;
    o.insert(QStringLiteral("jid"), jid);
    if (!name.isEmpty())
        o.insert(QStringLiteral("name"), name);
    o.insert(QStringLiteral("status"), status);
    o.insert(QStringLiteral("ts"), double(ms));
    return o;
}

} // namespace

class TestChatInfo : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();
    void cleanup();

    void sortMembers();
    void groupMembers();
    void bigGroupAvatarsCapped();
    void lidChatHidesDigits();
    void smallAvatarUntilFull();
    void mergedChatReopens();
    // ui2
    void aboutLiveWithDate();
    void aboutWaitsForConnection();
    void keptPictureFirst();
    void sameFileReloaded();
    void removedPictureDropped();
    void pictureChangedBetweenVisits();
    void groupsInCommon();
    void callNumber();

    void receiptsSplit();
    void receiptTime();
    void receiptsEmptyAndFailed();
    void receiptReloads();

private:
    void push(const QJsonObject &event);
    void setMe();

    QScopedPointer<QTemporaryDir> dir_;
    QScopedPointer<WaSession> session_;
};

void TestChatInfo::initTestCase()
{
    qRegisterMetaType<QVector<int> >("QVector<int>");
    QString error;
    QVERIFY2(loadCore(&error), qPrintable(error));
}

void TestChatInfo::init()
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

void TestChatInfo::cleanup()
{
    session_.reset();
    Log::flush();
}

void TestChatInfo::push(const QJsonObject &event)
{
    QSignalSpy batch(session_->client(), SIGNAL(batchDone()));
    fake::push(event);
    QTRY_VERIFY(batch.count() >= 1);
}

void TestChatInfo::setMe()
{
    QJsonObject me;
    me.insert(QStringLiteral("jid"), QLatin1String(kMe));
    me.insert(QStringLiteral("lid"), QLatin1String(kMeLid));
    QJsonObject e = testutil::event(QStringLiteral("me"));
    e.insert(QStringLiteral("me"), me);
    push(e);
    QCOMPARE(json::str(session_->client()->me(), "lid"), QLatin1String(kMeLid));
}

// ----- участники -----

void TestChatInfo::sortMembers()
{
    // Sup groupInfo: мы, владелец, админы, с именами по алфавиту, номера.
    QVector<MemberRow> rows;
    rows << row(QStringLiteral("5@s.whatsapp.net"), QStringLiteral("+7 900 555-00-05"))
         << row(QStringLiteral("2@s.whatsapp.net"), QStringLiteral("Яна"))
         << row(QStringLiteral("3@lid"), QStringLiteral("участник без номера"))
         << row(QStringLiteral("4@s.whatsapp.net"), QStringLiteral("Вера"), QStringLiteral("админ"))
         << row(QStringLiteral("6@s.whatsapp.net"), QStringLiteral("Борис"))
         << row(QLatin1String(kMeLid), QStringLiteral("Вы"), QStringLiteral("админ"))
         << row(QStringLiteral("7@s.whatsapp.net"), QStringLiteral("Глеб"), QStringLiteral("владелец"))
         << row(QStringLiteral("8@s.whatsapp.net"), QStringLiteral("Алла"), QStringLiteral("админ"));
    ChatInfoView::sortMembers(&rows, QLatin1String(kMe), QLatin1String(kMeLid));
    QStringList names;
    for (int i = 0; i < rows.size(); ++i)
        names << rows.at(i).name;
    QCOMPARE(names, QStringList() << QStringLiteral("Вы") << QStringLiteral("Глеб") << QStringLiteral("Алла")
                                  << QStringLiteral("Вера") << QStringLiteral("Борис") << QStringLiteral("Яна")
                                  << QStringLiteral("+7 900 555-00-05") << QStringLiteral("участник без номера"));
}

void TestChatInfo::groupMembers()
{
    setMe();
    QJsonObject g;
    g.insert(QStringLiteral("subject"), QStringLiteral("Дача"));
    QJsonArray ps;
    ps << participant(QStringLiteral("79005550001@s.whatsapp.net"), QStringLiteral("Борис"))
       << participant(QStringLiteral("79005550002@s.whatsapp.net"), QStringLiteral("Вера"), QStringLiteral("admin"))
       << participant(QStringLiteral("22222222222222@lid"), QString())
       << participant(QLatin1String(kMe), QStringLiteral("Я сам"), QStringLiteral("admin"))
       << participant(QStringLiteral("79005550003@s.whatsapp.net"), QStringLiteral("+7 900 555-00-03"))
       << participant(QStringLiteral("79005550004@s.whatsapp.net"), QStringLiteral("Глеб"), QStringLiteral("superadmin"));
    g.insert(QStringLiteral("participants"), ps);
    fake::answer("wa_get_group", QString(), g);
    QScopedPointer<ChatInfoView> view(session_->createChatInfoView(group()));
    QSignalSpy header(view.data(), SIGNAL(membersHeaderChanged()));
    QTRY_COMPARE(header.count(), 1);
    QCOMPARE(view->membersHeader(), QStringLiteral("участники (6)"));
    MemberModel *m = view->members();
    QCOMPARE(m->count(), 6);
    // Мы - первыми и «Вы»; номер ниже.
    QCOMPARE(m->at(0).name, QStringLiteral("Вы"));
    QCOMPARE(m->at(0).detail, text::phone(QLatin1String(kMe)));
    QCOMPARE(m->at(0).role, QStringLiteral("админ"));
    QCOMPARE(m->at(1).name, QStringLiteral("Глеб"));
    QCOMPARE(m->at(1).role, QStringLiteral("владелец"));
    QCOMPARE(m->at(2).name, QStringLiteral("Вера"));
    QCOMPARE(m->at(2).detail, text::phone(QStringLiteral("79005550002@s.whatsapp.net")));
    QCOMPARE(m->at(3).name, QStringLiteral("Борис"));
    // «Имя» - номер: показывается номер, без повтора ниже.
    QCOMPARE(m->at(4).name, text::phone(QStringLiteral("79005550003@s.whatsapp.net")));
    QCOMPARE(m->at(4).detail, QString());
    // LID без имени: цифры LID не номер.
    QCOMPARE(m->at(5).name, QStringLiteral("участник без номера"));
    QVERIFY(!m->at(5).name.contains(QStringLiteral("2222")));
    // Роли для страницы.
    QCOMPARE(m->data(m->index(1), MemberModel::RoleTextRole).toString(), QStringLiteral("владелец"));
    QCOMPARE(m->data(m->index(3), MemberModel::RoleTextRole).toString(), QString());
    QCOMPARE(m->data(m->index(3), MemberModel::PlaceholderRole).toString(), QString(QChar(0xE13D)));
    QVERIFY(m->roleNames().values().contains("avatar"));
    // Нажатие: себя - никуда, другого - его чат.
    QCOMPARE(view->memberChat(0), QString());
    QCOMPARE(view->memberChat(1), QStringLiteral("79005550004@s.whatsapp.net"));
    QCOMPARE(view->memberChat(5), QStringLiteral("22222222222222@lid"));
    QCOMPARE(view->memberChat(6), QString());
    QCOMPARE(view->mediaText(), QStringLiteral("медиа, ссылки и документы"));
}

void TestChatInfo::bigGroupAvatarsCapped()
{
    // Список участников не виртуальный: XAML читает роль avatar у всех строк
    // сразу. Спрашиваются только первые MemberModel::kAvatarRows, а ушла
    // страница - ещё не начатые запросы её участников отменяются (группа на
    // тысячу человек не шлёт тысячу запросов с учётной записи человека).
    setMe();
    auto bigGroup = [](const QString &prefix, int n) -> QJsonObject {
        QJsonObject g;
        QJsonArray ps;
        for (int i = 0; i < n; ++i)
            ps << participant(prefix + QStringLiteral("%1@s.whatsapp.net").arg(i, 7, 10, QLatin1Char('0')),
                              QStringLiteral("Участник %1").arg(i));
        g.insert(QStringLiteral("participants"), ps);
        return g;
    };
    auto asked = [](const QString &prefix) -> int {
        const QStringList calls = fake::calls("wa_profile_picture");
        int n = 0;
        for (int i = 0; i < calls.size(); ++i)
            n += calls.at(i).startsWith(prefix) ? 1 : 0;
        return n;
    };
    fake::answer("wa_get_group", QString(), bigGroup(QStringLiteral("7911"), 200));
    {
        QScopedPointer<ChatInfoView> view(session_->createChatInfoView(group()));
        MemberModel *m = view->members();
        QTRY_COMPARE(m->count(), 200);
        for (int i = 0; i < m->count(); ++i)
            m->data(m->index(i), MemberModel::AvatarRole);
        QTRY_COMPARE(asked(QStringLiteral("7911")), int(MemberModel::kAvatarRows));
        QTest::qWait(200);
        QCOMPARE(asked(QStringLiteral("7911")), int(MemberModel::kAvatarRows));
    }

    // Ушли со страницы, пока запросы ждали очереди: не начатые - не идут.
    fake::answer("wa_get_group", QString(), bigGroup(QStringLiteral("7922"), 100));
    ::fake_hold("wa_profile_picture", 1);
    {
        QScopedPointer<ChatInfoView> view(session_->createChatInfoView(group()));
        MemberModel *m = view->members();
        QTRY_COMPARE(m->count(), 100);
        for (int i = 0; i < m->count(); ++i)
            m->data(m->index(i), MemberModel::AvatarRole);
        QTRY_COMPARE(::fake_held_calls("wa_profile_picture"), 2);
    }
    ::fake_hold("wa_profile_picture", 0);
    QTest::qWait(300);
    QVERIFY2(asked(QStringLiteral("7922")) <= 2, qPrintable(QString::number(asked(QStringLiteral("7922")))));
}

void TestChatInfo::lidChatHidesDigits()
{
    QScopedPointer<ChatInfoView> lid(session_->createChatInfoView(QStringLiteral("33333333333333@lid")));
    QCOMPARE(lid->phoneText(), QStringLiteral("номер скрыт"));
    QScopedPointer<ChatInfoView> pn(session_->createChatInfoView(QStringLiteral("79001234567@s.whatsapp.net")));
    QCOMPARE(pn->phoneText(), text::phone(QStringLiteral("79001234567@s.whatsapp.net")));
}

void TestChatInfo::smallAvatarUntilFull()
{
    // Sup: маленькая из списка чатов сразу, большая - когда придёт.
    const QString anna = QStringLiteral("79001234567@s.whatsapp.net");
    fake::answer("wa_profile_picture", anna + QStringLiteral("\t0"), QByteArray("C:\\wa\\small.jpg"));
    QScopedPointer<ChatInfoView> view(session_->createChatInfoView(anna));
    QTRY_COMPARE(view->avatar(), QStringLiteral("C:\\wa\\small.jpg"));
    QVERIFY(!view->fullAvatar());
    QTest::qWait(30);
    QCOMPARE(view->avatar(), QStringLiteral("C:\\wa\\small.jpg"));     // большой нет - маленькая остаётся

    fake::answer("wa_profile_picture", anna + QStringLiteral("\t1"), QByteArray("C:\\wa\\full.jpg"));
    QScopedPointer<ChatInfoView> second(session_->createChatInfoView(anna));
    QTRY_COMPARE(second->avatar(), QStringLiteral("C:\\wa\\full.jpg"));
    QVERIFY(second->fullAvatar());
    // Сменилась аватарка - маленькая заново, но большую она не заменяет.
    QJsonObject e = testutil::event(QStringLiteral("avatar"));
    e.insert(QStringLiteral("jid"), anna);
    push(e);
    QTest::qWait(50);
    QCOMPARE(second->avatar(), QStringLiteral("C:\\wa\\full.jpg"));
}

void TestChatInfo::mergedChatReopens()
{
    QScopedPointer<ChatInfoView> view(session_->createChatInfoView(QStringLiteral("44444444444444@lid")));
    QSignalSpy reopen(view.data(), SIGNAL(reopenAs(QString)));
    QSignalSpy deleted(view.data(), SIGNAL(deleted()));
    QJsonObject e = testutil::event(QStringLiteral("chat_delete"));
    e.insert(QStringLiteral("chat"), QStringLiteral("44444444444444@lid"));
    e.insert(QStringLiteral("mergedInto"), QStringLiteral("79001234567@s.whatsapp.net"));
    push(e);
    QCOMPARE(reopen.count(), 1);
    QCOMPARE(reopen.at(0).at(0).toString(), QStringLiteral("79001234567@s.whatsapp.net"));
    QCOMPARE(deleted.count(), 0);

    // Удалён по-настоящему - «удалён».
    QScopedPointer<ChatInfoView> plain(session_->createChatInfoView(QStringLiteral("79001234567@s.whatsapp.net")));
    QSignalSpy plainDeleted(plain.data(), SIGNAL(deleted()));
    QJsonObject d = testutil::event(QStringLiteral("chat_delete"));
    d.insert(QStringLiteral("chat"), QStringLiteral("79001234567@s.whatsapp.net"));
    push(d);
    QCOMPARE(plainDeleted.count(), 1);
}

// ----- сведения о сообщении -----

void TestChatInfo::receiptsSplit()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QJsonObject m;
    m.insert(QStringLiteral("chat"), group());
    m.insert(QStringLiteral("id"), QStringLiteral("M1"));
    m.insert(QStringLiteral("kind"), QStringLiteral("text"));
    m.insert(QStringLiteral("text"), QStringLiteral("едем *в субботу*\nв 10"));
    m.insert(QStringLiteral("ts"), 1741777500.0);
    m.insert(QStringLiteral("fromMe"), true);
    fake::answer("wa_get_message", QString(), m);
    QJsonArray list;
    list << receipt(QStringLiteral("79005550001@s.whatsapp.net"), QStringLiteral("Борис"), 5, now)
         << receipt(QStringLiteral("79005550002@s.whatsapp.net"), QStringLiteral("Вера"), 4, now)
         << receipt(QStringLiteral("79005550003@s.whatsapp.net"), QStringLiteral("+7 900 555-00-03"), 3, now)
         << receipt(QStringLiteral("55555555555555@lid"), QString(), 3, 0);
    fake::answer("wa_get_receipts", group() + QStringLiteral("\tM1"), list);
    QScopedPointer<MessageInfoView> view(session_->createMessageInfoView(group(), QStringLiteral("M1")));
    QSignalSpy receipts(view.data(), SIGNAL(receiptsChanged()));
    QTRY_VERIFY(receipts.count() >= 1);
    QTRY_VERIFY(!view->preview().isEmpty());
    QCOMPARE(view->preview(), text::oneLine(text::quotePreview(QStringLiteral("text"), json::str(m, "text"))));
    QCOMPARE(view->sentText(), QStringLiteral("отправлено ") + text::stamp(1741777500));
    QCOMPARE(view->readHeader(), QStringLiteral("прочитано (2)"));
    QCOMPARE(view->deliveredHeader(), QStringLiteral("доставлено (2)"));
    QVERIFY(view->readShown());
    QVERIFY(view->deliveredShown());
    QCOMPARE(view->emptyText(), QString());
    const QString time = MessageInfoView::receiptTime(now);
    QCOMPARE(view->readers()->at(0).name, QStringLiteral("Борис"));
    QCOMPARE(view->readers()->at(0).detail, time + QStringLiteral(" · прослушано"));
    QCOMPARE(view->readers()->at(1).detail, time);
    // Имя-номер - номер, LID - не цифры LID.
    QCOMPARE(view->receivers()->at(0).name, text::Names::get(QStringLiteral("79005550003@s.whatsapp.net")));
    QCOMPARE(view->receivers()->at(1).name, QStringLiteral("участник без номера"));
    QCOMPARE(view->receivers()->at(1).detail, QString());
}

void TestChatInfo::receiptTime()
{
    const QDateTime now = QDateTime::currentDateTime();
    const QDateTime today(now.date(), QTime(14, 5));
    QCOMPARE(MessageInfoView::receiptTime(today.toMSecsSinceEpoch()), QStringLiteral("сегодня, 14:05"));
    QCOMPARE(MessageInfoView::receiptTime(today.addDays(-1).toMSecsSinceEpoch()), QStringLiteral("вчера, 14:05"));
    const QDateTime old(QDate(2025, 3, 12), QTime(9, 30));
    QCOMPARE(MessageInfoView::receiptTime(old.toMSecsSinceEpoch()), QStringLiteral("12.03.25, 09:30"));
    QCOMPARE(MessageInfoView::receiptTime(0), QString());
}

void TestChatInfo::receiptsEmptyAndFailed()
{
    QScopedPointer<MessageInfoView> empty(session_->createMessageInfoView(group(), QStringLiteral("M2")));
    QTRY_COMPARE(empty->emptyText(), QStringLiteral("Пока никто не получил это сообщение."));
    QVERIFY(!empty->readShown());
    QVERIFY(!empty->deliveredShown());
    QCOMPARE(empty->readHeader(), QStringLiteral("прочитано (0)"));

    fake::fail("wa_get_receipts", QString(), QStringLiteral("store closed"));
    QScopedPointer<MessageInfoView> failed(session_->createMessageInfoView(group(), QStringLiteral("M3")));
    QTRY_COMPARE(failed->emptyText(), QStringLiteral("Не получить: store closed"));
}

void TestChatInfo::receiptReloads()
{
    // Квитанция участника поднимает статус сообщения: перечитать (раз на
    // пачку, через полсекунды).
    QScopedPointer<MessageInfoView> view(session_->createMessageInfoView(group(), QStringLiteral("M4")));
    QTRY_COMPARE(fake::count("wa_get_receipts"), 1);
    QTRY_VERIFY(!view->emptyText().isEmpty());
    fake::answer("wa_get_receipts", QString(),
                 QJsonArray() << receipt(QStringLiteral("79005550001@s.whatsapp.net"), QStringLiteral("Борис"), 4,
                                         QDateTime::currentMSecsSinceEpoch()));
    QJsonObject m;
    m.insert(QStringLiteral("chat"), group());
    m.insert(QStringLiteral("id"), QStringLiteral("M4"));
    m.insert(QStringLiteral("status"), 4);
    QJsonObject e = testutil::event(QStringLiteral("message_update"));
    e.insert(QStringLiteral("chat"), group());
    e.insert(QStringLiteral("message"), m);
    push(e);
    push(e);
    // Другое сообщение - мимо.
    m.insert(QStringLiteral("id"), QStringLiteral("M5"));
    e.insert(QStringLiteral("message"), m);
    push(e);
    QTRY_COMPARE(view->readHeader(), QStringLiteral("прочитано (1)"));
    QTest::qWait(MessageInfoView::kReloadMs + 100);
    QCOMPARE(fake::count("wa_get_receipts"), 2);
    QCOMPARE(view->emptyText(), QString());
}

// ----- ui2: сведения человека, большая картинка, звонок, общие группы -----

void TestChatInfo::aboutLiveWithDate()
{
    const QString anna = QStringLiteral("79001234567@s.whatsapp.net");
    push(testutil::stateEvent(QStringLiteral("open"), 0, QString()));
    QJsonObject c;
    c.insert(QStringLiteral("jid"), anna);
    c.insert(QStringLiteral("notify"), QStringLiteral("Аня"));
    c.insert(QStringLiteral("status"), QStringLiteral("старое"));
    fake::answer("wa_get_contact", anna, c);
    ::fake_hold("wa_get_about", 1);
    QScopedPointer<ChatInfoView> view(session_->createChatInfoView(anna));
    // Сразу - сохранённое в карточке.
    QTRY_COMPARE(view->about(), QStringLiteral("~Аня\nстарое"));
    QVERIFY(view->hasAbout());
    QCOMPARE(view->aboutDate(), QString());
    QTRY_COMPARE(::fake_held_calls("wa_get_about"), 1);
    // Потом - свежее с WhatsApp и когда задано.
    QJsonObject a;
    a.insert(QStringLiteral("about"), QStringLiteral("На работе"));
    a.insert(QStringLiteral("setAt"), double(testutil::localSecs(QDate(2026, 3, 12), 12, 0)));
    fake::answer("wa_get_about", anna, a);
    QSignalSpy changed(view.data(), SIGNAL(aboutChanged()));
    ::fake_hold("wa_get_about", 0);
    QTRY_COMPARE(view->about(), QStringLiteral("~Аня\nНа работе"));
    QCOMPARE(view->aboutDate(), QStringLiteral("изменено 12 марта 2026"));
    QVERIFY(changed.count() >= 1);
    QCOMPARE(fake::lastCall("wa_get_about"), anna);
    QCOMPARE(fake::count("wa_get_about"), 1);

    // Свежий ответ пуст (нет сведений или скрыты) - сохранённое не показывается.
    QJsonObject none;
    none.insert(QStringLiteral("about"), QString());
    none.insert(QStringLiteral("setAt"), 0);
    fake::answer("wa_get_about", anna, none);
    QScopedPointer<ChatInfoView> hidden(session_->createChatInfoView(anna));
    QTRY_COMPARE(fake::count("wa_get_about"), 2);
    QTRY_COMPARE(hidden->about(), QStringLiteral("~Аня"));
    QCOMPARE(hidden->aboutDate(), QString());

    // Группа - не спрашивает (описание и дата - из wa_get_group).
    ::fake_clear_calls();
    QScopedPointer<ChatInfoView> g(session_->createChatInfoView(group()));
    QTest::qWait(100);
    QCOMPARE(fake::count("wa_get_about"), 0);
}

void TestChatInfo::aboutWaitsForConnection()
{
    // Без связи ядро отвечает ошибкой: спрашиваем, когда она появится.
    const QString anna = QStringLiteral("79001234567@s.whatsapp.net");
    QJsonObject c;
    c.insert(QStringLiteral("jid"), anna);
    c.insert(QStringLiteral("status"), QStringLiteral("сохранённое"));
    fake::answer("wa_get_contact", anna, c);
    QScopedPointer<ChatInfoView> view(session_->createChatInfoView(anna));
    QTRY_COMPARE(view->about(), QStringLiteral("сохранённое"));
    QTest::qWait(50);
    QCOMPARE(fake::count("wa_get_about"), 0);

    // Связь есть, но запрос не удался (408) - сохранённое остаётся, и при
    // следующем открытии соединения - снова.
    fake::fail("wa_get_about", QString(), QStringLiteral("timed out (408)"));
    push(testutil::stateEvent(QStringLiteral("open"), 0, QString()));
    QTRY_COMPARE(fake::count("wa_get_about"), 1);
    QTest::qWait(50);
    QCOMPARE(view->about(), QStringLiteral("сохранённое"));
    QJsonObject a;
    a.insert(QStringLiteral("about"), QStringLiteral("свежее"));
    a.insert(QStringLiteral("setAt"), 1700000000.0);
    fake::answer("wa_get_about", anna, a);
    push(testutil::stateEvent(QStringLiteral("connecting"), 0, QString()));
    push(testutil::stateEvent(QStringLiteral("open"), 0, QString()));
    QTRY_COMPARE(view->about(), QStringLiteral("свежее"));
    QVERIFY(!view->aboutDate().isEmpty());
    // Пришло - больше не спрашивает.
    const int asked = fake::count("wa_get_about");
    push(testutil::stateEvent(QStringLiteral("connecting"), 0, QString()));
    push(testutil::stateEvent(QStringLiteral("open"), 0, QString()));
    QTest::qWait(50);
    QCOMPARE(fake::count("wa_get_about"), asked);
}

void TestChatInfo::keptPictureFirst()
{
    // Sup fetchProfile: сохранённая большая - сразу (и уже открывается на весь
    // экран), свежая - когда придёт.
    const QString anna = QStringLiteral("79001234567@s.whatsapp.net");
    fake::answer("wa_profile_picture_ex", anna + QStringLiteral("\t3"), QByteArray("C:\\wa\\kept_full.jpg"));
    fake::answer("wa_profile_picture", anna + QStringLiteral("\t1"), QByteArray("C:\\wa\\fresh_full.jpg"));
    ::fake_hold("wa_profile_picture", 1);
    QScopedPointer<ChatInfoView> view(session_->createChatInfoView(anna));
    QTRY_COMPARE(view->avatar(), QStringLiteral("C:\\wa\\kept_full.jpg"));
    QVERIFY(view->fullAvatar());
    ::fake_hold("wa_profile_picture", 0);
    QTRY_COMPARE(view->avatar(), QStringLiteral("C:\\wa\\fresh_full.jpg"));
    // Флаги запроса сохранённой: WA_PIC_CACHED | WA_PIC_FULL.
    QCOMPARE(fake::lastCall("wa_profile_picture_ex"), anna + QStringLiteral("\t3"));

    // Свежая пришла раньше сохранённой - сохранённая её не сменяет.
    ::fake_hold("wa_profile_picture_ex", 1);
    QScopedPointer<ChatInfoView> second(session_->createChatInfoView(anna));
    QTRY_COMPARE(second->avatar(), QStringLiteral("C:\\wa\\fresh_full.jpg"));
    ::fake_hold("wa_profile_picture_ex", 0);
    QTest::qWait(100);
    QCOMPARE(second->avatar(), QStringLiteral("C:\\wa\\fresh_full.jpg"));

    // Свежей не получить (нет сети, сервер не ответил) - сохранённая остаётся.
    fake::fail("wa_profile_picture", anna + QStringLiteral("\t1"), QStringLiteral("not connected"));
    QScopedPointer<ChatInfoView> third(session_->createChatInfoView(anna));
    QTRY_COMPARE(third->avatar(), QStringLiteral("C:\\wa\\kept_full.jpg"));
    QTRY_VERIFY(fake::calls("wa_profile_picture").filter(anna + QStringLiteral("\t1")).size() >= 3);
    QTest::qWait(100);
    QCOMPARE(third->avatar(), QStringLiteral("C:\\wa\\kept_full.jpg"));
    QVERIFY(third->fullAvatar());
}

void TestChatInfo::sameFileReloaded()
{
    // Ядро держит большую в одном файле: свежая - тот же путь. Перекачана
    // (файл новее показанного) - картинку из кэша загрузчика прочь и путь
    // заново; не перекачана - ничего.
    const QString anna = QStringLiteral("79001234567@s.whatsapp.net");
    const QString path = QDir::toNativeSeparators(dir_->path() + QStringLiteral("/anna_full.jpg"));
    {
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("old");
    }
    fake::answer("wa_profile_picture_ex", anna, path.toUtf8());
    fake::answer("wa_profile_picture", anna + QStringLiteral("\t1"), path.toUtf8());
    QSignalSpy forgotten(session_->avatars(), SIGNAL(forgotten(QString)));

    // Не перекачана.
    QScopedPointer<ChatInfoView> same(session_->createChatInfoView(anna));
    QTRY_COMPARE(same->avatar(), path);
    QTRY_VERIFY(fake::calls("wa_profile_picture").contains(anna + QStringLiteral("\t1")));
    QTest::qWait(100);
    QCOMPARE(forgotten.count(), 0);

    // Перекачана, пока шёл запрос.
    ::fake_hold("wa_profile_picture", 1);
    QScopedPointer<ChatInfoView> view(session_->createChatInfoView(anna));
    QTRY_COMPARE(view->avatar(), path);
    QTRY_VERIFY(::fake_held_calls("wa_profile_picture") >= 1);
    QTest::qWait(30);
    {
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("fresh picture");
    }
    QSignalSpy changes(view.data(), SIGNAL(avatarChanged()));
    ::fake_hold("wa_profile_picture", 0);
    QTRY_COMPARE(forgotten.count(), 1);
    QCOMPARE(forgotten.at(0).at(0).toString(), path);
    QTRY_VERIFY(changes.count() >= 2);
    QCOMPARE(view->avatar(), path);
}

void TestChatInfo::removedPictureDropped()
{
    // Ревью ui2: человек убрал фото или скрыл его от нас. Сохранённая большая
    // показана сразу, свежий ответ - «нет картинки» (ядро стёрло файл):
    // убранная фотография не висит на странице и не открывается на весь
    // экран (стёртый файл) - снова маленькая из кэша аватарок, а большая -
    // прочь и из кэша картинок.
    const QString anna = QStringLiteral("79001234567@s.whatsapp.net");
    fake::answer("wa_profile_picture", anna + QStringLiteral("\t0"), QByteArray("C:\\wa\\small.jpg"));
    fake::answer("wa_profile_picture_ex", anna + QStringLiteral("\t3"), QByteArray("C:\\wa\\kept_full.jpg"));
    fake::answer("wa_profile_picture", anna + QStringLiteral("\t1"), QByteArray(""));
    QSignalSpy forgotten(session_->avatars(), SIGNAL(forgotten(QString)));
    ::fake_hold("wa_profile_picture", 1);
    QScopedPointer<ChatInfoView> view(session_->createChatInfoView(anna));
    QTRY_COMPARE(view->avatar(), QStringLiteral("C:\\wa\\kept_full.jpg"));
    QVERIFY(view->fullAvatar());
    ::fake_hold("wa_profile_picture", 0);
    QTRY_VERIFY(!view->fullAvatar());
    QTRY_COMPARE(view->avatar(), QStringLiteral("C:\\wa\\small.jpg"));
    QVERIFY(forgotten.count() >= 1);
    QCOMPARE(forgotten.at(0).at(0).toString(), QStringLiteral("C:\\wa\\kept_full.jpg"));
    // И так и остаётся.
    QTest::qWait(100);
    QCOMPARE(view->avatar(), QStringLiteral("C:\\wa\\small.jpg"));

    // Большой не было (сохранённой нет) - ответ «нет» ничего не трогает.
    fake::answer("wa_profile_picture_ex", anna + QStringLiteral("\t3"), QByteArray(""));
    QScopedPointer<ChatInfoView> second(session_->createChatInfoView(anna));
    QTRY_VERIFY(fake::calls("wa_profile_picture").filter(anna + QStringLiteral("\t1")).size() >= 2);
    QTest::qWait(100);
    QVERIFY(!second->fullAvatar());
    QCOMPARE(second->avatar(), QStringLiteral("C:\\wa\\small.jpg"));
}

void TestChatInfo::pictureChangedBetweenVisits()
{
    // Ревью ui2: ImageLoader держит разобранную большую по пути, а ядро кладёт
    // новую в тот же файл. Аватарка сменилась, пока страницы не было (событие
    // avatar), - большая выброшена из кэша картинок тоже; перекачана через
    // сутки без события - выбрасывается при следующем открытии, и путь
    // ставится заново.
    const QString anna = QStringLiteral("79001234567@s.whatsapp.net");
    const QString path = QDir::toNativeSeparators(dir_->path() + QStringLiteral("/anna_full.jpg"));
    {
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("old");
    }
    fake::answer("wa_profile_picture_ex", anna, path.toUtf8());
    fake::answer("wa_profile_picture", anna + QStringLiteral("\t1"), path.toUtf8());
    QSignalSpy forgotten(session_->avatars(), SIGNAL(forgotten(QString)));
    {
        QScopedPointer<ChatInfoView> first(session_->createChatInfoView(anna));
        QTRY_COMPARE(first->avatar(), path);
        QTRY_VERIFY(fake::calls("wa_profile_picture").contains(anna + QStringLiteral("\t1")));
        QTest::qWait(50);
    }
    QCOMPARE(forgotten.count(), 0);
    QJsonObject e = testutil::event(QStringLiteral("avatar"));
    e.insert(QStringLiteral("jid"), anna);
    push(e);
    QCOMPARE(forgotten.count(), 1);
    QCOMPARE(forgotten.at(0).at(0).toString(), path);

    // Снова открыли (путь запомнен заново), закрыли; файл перекачан.
    {
        QScopedPointer<ChatInfoView> second(session_->createChatInfoView(anna));
        QTRY_COMPARE(second->avatar(), path);
        QTRY_VERIFY(fake::calls("wa_profile_picture").filter(anna + QStringLiteral("\t1")).size() >= 2);
        QTest::qWait(50);
    }
    QCOMPARE(forgotten.count(), 1);
    {
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("fresh picture");
    }
    QScopedPointer<ChatInfoView> third(session_->createChatInfoView(anna));
    QTRY_COMPARE(forgotten.count(), 2);
    QCOMPARE(forgotten.at(1).at(0).toString(), path);
    QTRY_COMPARE(third->avatar(), path);
    QTRY_VERIFY(fake::calls("wa_profile_picture").filter(anna + QStringLiteral("\t1")).size() >= 3);
    QTest::qWait(50);
    QCOMPARE(forgotten.count(), 2);     // свежий ответ - тот же файл, уже показанный
}

void TestChatInfo::groupsInCommon()
{
    const QString anna = QStringLiteral("79001234567@s.whatsapp.net");
    QJsonObject c;
    c.insert(QStringLiteral("jid"), anna);
    QJsonArray groups;
    QJsonObject g1;
    g1.insert(QStringLiteral("jid"), QStringLiteral("120363000000000010@g.us"));
    g1.insert(QStringLiteral("title"), QStringLiteral("Дача"));
    QJsonObject g2;
    g2.insert(QStringLiteral("jid"), QStringLiteral("120363000000000011@g.us"));
    g2.insert(QStringLiteral("title"), QStringLiteral("Работа"));
    groups << g1 << g2;
    c.insert(QStringLiteral("groups"), groups);
    fake::answer("wa_get_contact", anna, c);
    QScopedPointer<ChatInfoView> view(session_->createChatInfoView(anna));
    QSignalSpy header(view.data(), SIGNAL(commonGroupsChanged()));
    QTRY_COMPARE(view->commonGroupsHeader(), QStringLiteral("общие группы (2)"));
    MemberModel *m = view->commonGroups();
    QCOMPARE(m->count(), 2);
    QCOMPARE(m->at(0).name, QStringLiteral("Дача"));
    QCOMPARE(m->at(1).name, QStringLiteral("Работа"));
    // Значок под аватаркой - группа; аватарка - у кэша (роль avatar).
    QCOMPARE(m->data(m->index(0), MemberModel::PlaceholderRole).toString(), QString(QChar(0xE125)));
    QCOMPARE(view->groupChat(1), QStringLiteral("120363000000000011@g.us"));
    QCOMPARE(view->groupChat(5), QString());
    // Участники у человека пусты, у группы общих групп нет.
    QCOMPARE(view->members()->count(), 0);

    // Общих нет - ни строк, ни заголовка.
    const QString boris = QStringLiteral("79005550002@s.whatsapp.net");
    QJsonObject b;
    b.insert(QStringLiteral("jid"), boris);
    fake::answer("wa_get_contact", boris, b);
    QScopedPointer<ChatInfoView> none(session_->createChatInfoView(boris));
    QTRY_COMPARE(fake::count("wa_get_contact"), 2);
    QTest::qWait(50);
    QCOMPARE(none->commonGroups()->count(), 0);
    QCOMPARE(none->commonGroupsHeader(), QString());
}

void TestChatInfo::callNumber()
{
    QCOMPARE(ChatInfoView::callNumberOf(QStringLiteral("79001234567@s.whatsapp.net")), QStringLiteral("+79001234567"));
    QCOMPARE(ChatInfoView::callNumberOf(QStringLiteral("79001234567:12@s.whatsapp.net")), QStringLiteral("+79001234567"));
    QCOMPARE(ChatInfoView::callNumberOf(QStringLiteral("33333333333333@lid")), QString());
    QCOMPARE(ChatInfoView::callNumberOf(group()), QString());
    QCOMPARE(ChatInfoView::callNumberOf(QStringLiteral("status@broadcast")), QString());

    QScopedPointer<ChatInfoView> person(session_->createChatInfoView(QStringLiteral("79001234567@s.whatsapp.net")));
    QCOMPARE(person->callNumber(), QStringLiteral("+79001234567"));
    QVERIFY(!person->callable());      // стол: звонить нечем
    QSignalSpy callable(person.data(), SIGNAL(callableChanged()));
    person->setCanCall(true);
    QVERIFY(person->callable());
    person->setCanCall(true);
    QCOMPARE(callable.count(), 1);

    QScopedPointer<ChatInfoView> lid(session_->createChatInfoView(QStringLiteral("33333333333333@lid")));
    lid->setCanCall(true);
    QVERIFY(!lid->callable());
    QScopedPointer<ChatInfoView> g(session_->createChatInfoView(group()));
    g->setCanCall(true);
    QVERIFY(!g->callable());
}

QTEST_GUILESS_MAIN(TestChatInfo)
#include "tst_chatinfo.moc"
