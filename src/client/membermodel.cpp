#include "pch_qt.h"
#include "membermodel.h"

namespace wa {

MemberModel::MemberModel(QObject *parent)
    : QAbstractListModel(parent)
{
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

} // namespace wa
