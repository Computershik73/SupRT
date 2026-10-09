#include "listmirror.h"

ListMirror::Stats::Stats()
    : inserts(0)
    , removes(0)
    , insertedRows(0)
    , removedRows(0)
    , resets(0)
    , moves(0)
    , layouts(0)
    , bulk(0)
    , maxBlock(0)
    , dataChanges(0)
{
}

ListMirror::ListMirror(QAbstractItemModel *model, int keyRole, QObject *parent)
    : QObject(parent)
    , model_(model)
    , keyRole_(keyRole)
    , roles_(model->roleNames())
    , nextSerial_(1)
{
    connect(model, &QAbstractItemModel::rowsInserted, this, &ListMirror::onInserted);
    connect(model, &QAbstractItemModel::rowsRemoved, this, &ListMirror::onRemoved);
    connect(model, &QAbstractItemModel::rowsMoved, this, &ListMirror::onMoved);
    connect(model, &QAbstractItemModel::layoutChanged, this, &ListMirror::onLayout);
    connect(model, &QAbstractItemModel::modelReset, this, &ListMirror::onReset);
    connect(model, &QAbstractItemModel::dataChanged, this, &ListMirror::onData);
    reloadAll();
}

ListMirror::Row ListMirror::read(int row)
{
    Row r;
    r.serial = nextSerial_++;
    const QModelIndex at = model_->index(row, 0);
    for (QHash<int, QByteArray>::const_iterator it = roles_.constBegin(); it != roles_.constEnd(); ++it)
        r.values.insert(it.key(), model_->data(at, it.key()));
    return r;
}

void ListMirror::reloadAll()
{
    rows_.clear();
    const int n = model_->rowCount();
    for (int i = 0; i < n; ++i)
        rows_.append(read(i));
}

QStringList ListMirror::keys() const
{
    QStringList out;
    for (int i = 0; i < rows_.size(); ++i)
        out.append(rows_.at(i).values.value(keyRole_).toString());
    return out;
}

QStringList ListMirror::modelKeys() const
{
    QStringList out;
    const int n = model_->rowCount();
    for (int i = 0; i < n; ++i)
        out.append(model_->data(model_->index(i, 0), keyRole_).toString());
    return out;
}

QVariant ListMirror::value(int row, const QByteArray &roleName) const
{
    if (row < 0 || row >= rows_.size())
        return QVariant();
    const int role = roles_.key(roleName, -1);
    return rows_.at(row).values.value(role);
}

QString ListMirror::verify() const
{
    const int n = model_->rowCount();
    if (n != rows_.size())
        return QStringLiteral("rows: mirror %1, model %2").arg(rows_.size()).arg(n);
    for (int i = 0; i < n; ++i) {
        const QModelIndex at = model_->index(i, 0);
        for (QHash<int, QByteArray>::const_iterator it = roles_.constBegin(); it != roles_.constEnd(); ++it) {
            const QVariant now = model_->data(at, it.key());
            const QVariant seen = rows_.at(i).values.value(it.key());
            if (now != seen) {
                return QStringLiteral("row %1 role %2: mirror '%3', model '%4'")
                    .arg(i).arg(QString::fromLatin1(it.value()))
                    .arg(seen.toString()).arg(now.toString());
            }
        }
    }
    return QString();
}

QHash<QString, int> ListMirror::serials() const
{
    QHash<QString, int> out;
    for (int i = 0; i < rows_.size(); ++i)
        out.insert(rows_.at(i).values.value(keyRole_).toString(), rows_.at(i).serial);
    return out;
}

QStringList ListMirror::reinsertedSince(const QHash<QString, int> &before) const
{
    QStringList out;
    const QHash<QString, int> now = serials();
    for (QHash<QString, int>::const_iterator it = now.constBegin(); it != now.constEnd(); ++it) {
        if (before.contains(it.key()) && before.value(it.key()) != it.value())
            out.append(it.key());
    }
    out.sort();
    return out;
}

void ListMirror::onInserted(const QModelIndex &parent, int first, int last)
{
    if (parent.isValid())
        return;
    const int count = last - first + 1;
    ++stats_.inserts;
    stats_.insertedRows += count;
    if (count > stats_.maxBlock)
        stats_.maxBlock = count;
    if (count >= int(kBulkChangeThreshold))
        ++stats_.bulk;
    for (int row = first; row <= last; ++row)
        rows_.insert(row, read(row));
}

void ListMirror::onRemoved(const QModelIndex &parent, int first, int last)
{
    if (parent.isValid())
        return;
    const int count = last - first + 1;
    ++stats_.removes;
    stats_.removedRows += count;
    if (count > stats_.maxBlock)
        stats_.maxBlock = count;
    if (count >= int(kBulkChangeThreshold))
        ++stats_.bulk;
    rows_.remove(first, count);
}

void ListMirror::onMoved()
{
    ++stats_.moves;
    reloadAll();
}

void ListMirror::onLayout()
{
    ++stats_.layouts;
    reloadAll();
}

void ListMirror::onReset()
{
    ++stats_.resets;
    reloadAll();
}

void ListMirror::onData(const QModelIndex &topLeft, const QModelIndex &bottomRight, const QVector<int> &roles)
{
    ++stats_.dataChanges;
    for (int row = topLeft.row(); row <= bottomRight.row() && row < rows_.size(); ++row) {
        const QModelIndex at = model_->index(row, 0);
        if (roles.isEmpty()) {
            for (QHash<int, QByteArray>::const_iterator it = roles_.constBegin(); it != roles_.constEnd(); ++it)
                rows_[row].values.insert(it.key(), model_->data(at, it.key()));
        } else {
            for (int i = 0; i < roles.size(); ++i) {
                if (roles_.contains(roles.at(i)))
                    rows_[row].values.insert(roles.at(i), model_->data(at, roles.at(i)));
            }
        }
    }
}
