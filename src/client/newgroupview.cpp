#include "pch_qt.h"
#include "newgroupview.h"

#include <QtCore/QJsonArray>

#include "session.h"
#include "json/jsonread.h"
#include "log/log.h"
#include "wa/waclient.h"

namespace wa {

NewGroupView::NewGroupView(WaSession *session, QObject *parent)
    : QObject(parent)
    , session_(session)
    , people_(new ContactListModel(session->avatars(), this))
    , hint_(QStringLiteral("Отметьте участников — хотя бы одного."))
    , loading_(true)
    , creating_(false)
    , lastCanCreate_(false)
{
    NewGroupView *self = this;
    session_->client()->getContacts(QString(), this, [self](const Reply &r) {
        self->setBusy(false, self->creating_);
        if (!r.ok) {
            Log::fail(QStringLiteral("chat"), QStringLiteral("контакты для группы"), r.error);
            return;
        }
        QVector<ContactRow> rows;
        const QJsonArray list = r.array();
        for (int i = 0; i < list.size(); ++i)
            rows.append(ContactRow::fromJson(list.at(i).toObject()));
        self->people_->setRows(rows);
        if (rows.isEmpty()) {
            self->hint_ = QStringLiteral("Контактов пока нет: они приходят с телефона вместе с историей.");
            Q_EMIT self->hintChanged();
        }
    });
}

void NewGroupView::setSubject(const QString &value)
{
    if (value == subject_)
        return;
    subject_ = value;
    Q_EMIT subjectChanged();
    updateCanCreate();
}

bool NewGroupView::canCreate() const
{
    return !creating_ && !subject_.trimmed().isEmpty() && !selected_.isEmpty();
}

void NewGroupView::setSelected(const QStringList &jids)
{
    selected_ = jids;
    updateCanCreate();
}

void NewGroupView::create()
{
    if (!canCreate())
        return;
    setBusy(loading_, true);
    NewGroupView *self = this;
    session_->client()->createGroup(subject_.trimmed(), selected_, this, [self](const Reply &r) {
        self->setBusy(self->loading_, false);
        if (!r.ok) {
            Log::fail(QStringLiteral("chat"), QStringLiteral("группа не создалась"), r.error);
            Q_EMIT self->alert(QStringLiteral("Группа не создалась"),
                               r.notConnected() ? QStringLiteral("Нет соединения с WhatsApp.") : r.error);
            return;
        }
        const QString jid = json::str(r.object(), "jid");
        if (jid.isEmpty())
            return;
        Q_EMIT self->created(jid);
    });
}

void NewGroupView::setBusy(bool loading, bool creating)
{
    const bool wasBusy = busy();
    loading_ = loading;
    creating_ = creating;
    if (busy() != wasBusy)
        Q_EMIT busyChanged();
    updateCanCreate();
}

void NewGroupView::updateCanCreate()
{
    const bool can = canCreate();
    if (can == lastCanCreate_)
        return;
    lastCanCreate_ = can;
    Q_EMIT canCreateChanged();
}

} // namespace wa
