// client/contactlistmodel: вкладка «контакты» (Models/ContactItem.cs).
//
// Подпись - статус, а без него номер (Formats.Phone); имя запоминается для
// служебных строк. Список меняется только целиком (setRows - сброс): ядро
// не шлёт событий по одному контакту, а C#-страница так же очищала список и
// заполняла заново. Через ListMirror проверяется, что XAML видит то же, что
// в data(), и что перемещений и layoutChanged нет.

#include <QtTest/QtTest>

#include "avatarcache.h"
#include "contactlistmodel.h"
#include "support/listmirror.h"
#include "text/names.h"
#include "wa/waclient.h"

using namespace wa;

class TestContactListModel : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void init();
    void cleanup();
    void fromJson();
    void roles();
    void setRows();
    void avatarChanged();

private:
    WaClient *client_;
    AvatarCache *avatars_;
    ContactListModel *model_;
    ListMirror *mirror_;
};

namespace {

QJsonObject contact(const QString &jid, const QString &title, const QString &status)
{
    QJsonObject o;
    o.insert(QStringLiteral("jid"), jid);
    o.insert(QStringLiteral("title"), title);
    o.insert(QStringLiteral("phoneNumber"), jid.left(jid.indexOf(QLatin1Char('@'))));
    if (!status.isEmpty())
        o.insert(QStringLiteral("status"), status);
    return o;
}

QVector<ContactRow> people(int n)
{
    QVector<ContactRow> out;
    for (int i = 0; i < n; ++i)
        out.append(ContactRow::fromJson(contact(QStringLiteral("7900000%1@s.whatsapp.net").arg(i, 4, 10, QLatin1Char('0')),
                                                QStringLiteral("Контакт %1").arg(i), QString())));
    return out;
}

} // namespace

void TestContactListModel::init()
{
    qRegisterMetaType<QVector<int> >("QVector<int>");
    client_ = new WaClient;
    avatars_ = new AvatarCache(client_);
    model_ = new ContactListModel(avatars_);
    mirror_ = new ListMirror(model_, ContactListModel::JidRole);
}

void TestContactListModel::cleanup()
{
    delete mirror_;
    delete model_;
    delete avatars_;
    delete client_;
}

void TestContactListModel::fromJson()
{
    const ContactRow withStatus = ContactRow::fromJson(
        contact(QStringLiteral("79001234567@s.whatsapp.net"), QStringLiteral("Анна"), QStringLiteral("На связи")));
    QCOMPARE(withStatus.jid, QStringLiteral("79001234567@s.whatsapp.net"));
    QCOMPARE(withStatus.title, QStringLiteral("Анна"));
    QCOMPARE(withStatus.phone, QStringLiteral("79001234567"));
    QCOMPARE(withStatus.subtitle, QStringLiteral("На связи"));
    QCOMPARE(text::Names::get(withStatus.jid), QStringLiteral("Анна"));

    const ContactRow noStatus = ContactRow::fromJson(
        contact(QStringLiteral("79007654321@s.whatsapp.net"), QStringLiteral("Борис"), QString()));
    QCOMPARE(noStatus.subtitle, QStringLiteral("+7 900 765-43-21"));

    const ContactRow empty = ContactRow::fromJson(QJsonObject());
    QCOMPARE(empty.subtitle, QString());
}

void TestContactListModel::roles()
{
    const QHash<int, QByteArray> names = model_->roleNames();
    QCOMPARE(names.size(), 5);
    QCOMPARE(names.value(ContactListModel::JidRole), QByteArray("jid"));
    QCOMPARE(names.value(ContactListModel::TitleRole), QByteArray("title"));
    QCOMPARE(names.value(ContactListModel::SubtitleRole), QByteArray("subtitle"));
    QCOMPARE(names.value(ContactListModel::PhoneRole), QByteArray("phone"));
    QCOMPARE(names.value(ContactListModel::AvatarRole), QByteArray("avatar"));

    model_->setRows(people(2));
    const QModelIndex a = model_->index(1);
    QCOMPARE(model_->data(a, Qt::DisplayRole).toString(), QStringLiteral("Контакт 1"));
    QCOMPARE(model_->data(a, ContactListModel::TitleRole).toString(), QStringLiteral("Контакт 1"));
    QCOMPARE(model_->data(a, ContactListModel::SubtitleRole).toString(), QStringLiteral("+7 900 000-00-01"));
    QCOMPARE(model_->data(a, ContactListModel::PhoneRole).toString(), QStringLiteral("79000000001"));
    QCOMPARE(model_->data(a, ContactListModel::AvatarRole).toString(), QString());
    QVERIFY(!model_->data(model_->index(9), ContactListModel::TitleRole).isValid());
    QCOMPARE(model_->jidAt(0), QStringLiteral("79000000000@s.whatsapp.net"));
    QCOMPARE(model_->jidAt(-1), QString());
    QCOMPARE(model_->rowCount(a), 0);
}

void TestContactListModel::setRows()
{
    QSignalSpy count(model_, SIGNAL(countChanged()));
    model_->setRows(people(40));
    QCOMPARE(model_->count(), 40);
    QCOMPARE(count.count(), 1);
    model_->setRows(people(40));            // столько же - countChanged не нужен
    QCOMPARE(count.count(), 1);
    model_->setRows(people(3));
    QCOMPARE(count.count(), 2);
    QCOMPARE(model_->property("count").toInt(), 3);
    QCOMPARE(mirror_->stats().resets, 3);
    QCOMPARE(mirror_->stats().moves, 0);
    QCOMPARE(mirror_->stats().layouts, 0);
    QCOMPARE(mirror_->stats().inserts, 0);
    const QString problem = mirror_->verify();
    QVERIFY2(problem.isEmpty(), qPrintable(problem));
}

void TestContactListModel::avatarChanged()
{
    model_->setRows(people(4));
    QTest::qWait(50);                        // запросы аватарок (без ядра - неудача)
    QSignalSpy changed(model_, SIGNAL(dataChanged(QModelIndex,QModelIndex,QVector<int>)));
    avatars_->forget(QStringLiteral("79000000002@s.whatsapp.net"));
    QCOMPARE(changed.count(), 1);
    QCOMPARE(changed.at(0).at(0).value<QModelIndex>().row(), 2);
    QCOMPARE(changed.at(0).at(2).value<QVector<int> >(), QVector<int>() << ContactListModel::AvatarRole);
    const QString problem = mirror_->verify();
    QVERIFY2(problem.isEmpty(), qPrintable(problem));
}

QTEST_GUILESS_MAIN(TestContactListModel)
#include "tst_contactlistmodel.moc"
