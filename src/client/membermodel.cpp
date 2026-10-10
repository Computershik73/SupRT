#include "pch_qt.h"
#include "membermodel.h"

#include "avatarcache.h"

namespace wa {

MemberModel::MemberModel(QObject *parent)
    : QAbstractListModel(parent)
    , avatars_(nullptr)
    , placeholder_(0xE13D)
{
}

MemberModel::MemberModel(AvatarCache *avatars, QObject *parent)
    : QAbstractListModel(parent)
    , avatars_(avatars)
    , placeholder_(0xE13D)
{
    if (avatars_)
        connect(avatars_.data(), &AvatarCache::changed, this, &MemberModel::onAvatar);
}

MemberModel::~MemberModel()
{
    // ui1: страница ушла - её ещё не начатые запросы аватарок не нужны.
    if (!avatars_)
        return;
    // Только тех, о ком спросила она сама: аватарку, которой ждёт и список
    // чатов, не отменяем.
    avatars_->dropQueued(asked_.toList());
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
        // нет среди чатов, иначе никто бы и не спросил (Sup: fetchAvatar). Но
        // только первых kAvatarRows: список не виртуальный (см. выше).
        if (!avatars_)
            return QString();
        if (index.row() >= int(kAvatarRows))
            return avatars_->known(r.jid);
        if (!avatars_->contains(r.jid))
            asked_.insert(r.jid);
        return avatars_->path(r.jid);
    case PlaceholderRole:
        return QString(QChar(placeholder_));    // Segoe UI Symbol: человек (ui2: или группа)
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
