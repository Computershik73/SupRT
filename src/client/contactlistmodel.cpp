#include "pch_qt.h"
#include "contactlistmodel.h"

#include "avatarcache.h"
#include "json/jsonread.h"
#include "text/formats.h"
#include "text/names.h"

namespace wa {

ContactRow ContactRow::fromJson(const QJsonObject &o)
{
    ContactRow r;
    r.jid = json::str(o, "jid");
    r.title = json::str(o, "title");
    r.phone = json::str(o, "phoneNumber");
    const QString status = json::str(o, "status");
    r.subtitle = !status.isEmpty() ? status : text::phone(r.jid);
    text::Names::remember(r.jid, r.title);
    return r;
}

ContactListModel::ContactListModel(AvatarCache *avatars, QObject *parent)
    : QAbstractListModel(parent)
    , avatars_(avatars)
{
    connect(avatars_, &AvatarCache::changed, this, &ContactListModel::onAvatar);
}

int ContactListModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : rows_.size();
}

QVariant ContactListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= rows_.size())
        return QVariant();
    const ContactRow &r = rows_.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
    case TitleRole:
        return r.title;
    case JidRole:
        return r.jid;
    case SubtitleRole:
        return r.subtitle;
    case PhoneRole:
        return r.phone;
    case AvatarRole:
        return avatars_->path(r.jid);
    default:
        return QVariant();
    }
}

QHash<int, QByteArray> ContactListModel::roleNames() const
{
    QHash<int, QByteArray> roles;
    roles.insert(JidRole, "jid");
    roles.insert(TitleRole, "title");
    roles.insert(SubtitleRole, "subtitle");
    roles.insert(PhoneRole, "phone");
    roles.insert(AvatarRole, "avatar");
    return roles;
}

QString ContactListModel::jidAt(int row) const
{
    return row >= 0 && row < rows_.size() ? rows_.at(row).jid : QString();
}

void ContactListModel::setRows(const QVector<ContactRow> &rows)
{
    const int oldCount = rows_.size();
    beginResetModel();
    rows_ = rows;
    endResetModel();
    if (oldCount != rows_.size())
        Q_EMIT countChanged();
}

void ContactListModel::onAvatar(const QString &jid)
{
    for (int i = 0; i < rows_.size(); ++i) {
        if (rows_.at(i).jid == jid) {
            const QModelIndex at = index(i);
            Q_EMIT dataChanged(at, at, QVector<int>() << AvatarRole);
        }
    }
}

} // namespace wa
