#include "pch_qt.h"
#include "membermodel.h"

#include "avatarcache.h"

namespace wa {

MemberModel::MemberModel(QObject *parent)
    : QAbstractListModel(parent)
    , avatars_(nullptr)
{
}

MemberModel::MemberModel(AvatarCache *avatars, QObject *parent)
    : QAbstractListModel(parent)
    , avatars_(avatars)
{
    if (avatars_)
        connect(avatars_, &AvatarCache::changed, this, &MemberModel::onAvatar);
}

int MemberModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : rows_.size();
}

QVariant MemberModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= rows_.size())
        return QVariant();
    const MemberRow &r = rows_.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
    case NameRole:
        return r.name;
    case JidRole:
        return r.jid;
    case DetailRole:
        return r.detail;
    // ui1
    case AvatarRole:
        // Чтение роли и есть запрос (как в списке чатов): участников, которых
        // нет среди чатов, иначе никто бы и не спросил (Sup: fetchAvatar).
        return avatars_ ? avatars_->path(r.jid) : QString();
    case PlaceholderRole:
        return QString(QChar(0xE13D));      // Segoe UI Symbol: человек
    case RoleTextRole:
        return r.role;
    default:
        return QVariant();
    }
}

QHash<int, QByteArray> MemberModel::roleNames() const
{
    QHash<int, QByteArray> roles;
    roles.insert(JidRole, "jid");
    roles.insert(NameRole, "name");
    roles.insert(DetailRole, "detail");
    // ui1
    roles.insert(AvatarRole, "avatar");
    roles.insert(PlaceholderRole, "placeholder");
    roles.insert(RoleTextRole, "roleText");
    return roles;
}

QString MemberModel::jidAt(int row) const
{
    return row >= 0 && row < rows_.size() ? rows_.at(row).jid : QString();
}

void MemberModel::setRows(const QVector<MemberRow> &rows)
{
    const int oldCount = rows_.size();
    beginResetModel();
    rows_ = rows;
    endResetModel();
    if (oldCount != rows_.size())
        Q_EMIT countChanged();
}

void MemberModel::onAvatar(const QString &jid)
{
    for (int i = 0; i < rows_.size(); ++i) {
        if (rows_.at(i).jid != jid)
            continue;
        const QModelIndex at = index(i);
        Q_EMIT dataChanged(at, at, QVector<int>() << AvatarRole);
    }
}

} // namespace wa
