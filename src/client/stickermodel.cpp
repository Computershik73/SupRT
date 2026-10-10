#include "pch_qt.h"
#include "stickermodel.h"

#include "json/jsonread.h"

namespace wa {

StickerRow StickerRow::fromJson(const QJsonObject &o)
{
    StickerRow r;
    r.path = json::str(o, "path");
    r.width = int(json::num(o, "width"));
    r.height = int(json::num(o, "height"));
    r.animated = json::flag(o, "animated");
    r.favorite = json::flag(o, "favorite");
    r.key = json::str(o, "key");
    r.chat = json::str(o, "chat");
    r.id = json::str(o, "id");
    return r;
}

StickerModel::StickerModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int StickerModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : rows_.size();
}

QVariant StickerModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= rows_.size())
        return QVariant();
    const StickerRow &r = rows_.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
        // Имя строки для экранного диктора.
        return r.favorite ? QStringLiteral("избранный стикер") : QStringLiteral("стикер");
    case PathRole:
        return r.path;
    case FavoriteRole:
        return r.favorite;
    case AnimatedRole:
        return r.animated;
    default:
        return QVariant();
    }
}

QHash<int, QByteArray> StickerModel::roleNames() const
{
    QHash<int, QByteArray> roles;
    roles.insert(PathRole, "path");
    roles.insert(FavoriteRole, "favorite");
    roles.insert(AnimatedRole, "animated");
    return roles;
}

QString StickerModel::pathAt(int row) const
{
    return row >= 0 && row < rows_.size() ? rows_.at(row).path : QString();
}

void StickerModel::setRows(const QJsonArray &array)
{
    QVector<StickerRow> rows;
    rows.reserve(array.size());
    for (int i = 0; i < array.size(); ++i) {
        const StickerRow r = StickerRow::fromJson(array.at(i).toObject());
        if (!r.path.isEmpty())
            rows.append(r);
    }
    // Тот же список (панель открыли снова, избранное не менялось) - без
    // сброса: сетка не мигает и прокрутка не теряется.
    bool same = rows.size() == rows_.size();
    for (int i = 0; same && i < rows.size(); ++i)
        same = rows.at(i).path == rows_.at(i).path && rows.at(i).favorite == rows_.at(i).favorite;
    if (same)
        return;
    const int before = rows_.size();
    beginResetModel();
    rows_ = rows;
    endResetModel();
    if (before != rows_.size())
        Q_EMIT countChanged();
}

} // namespace wa
