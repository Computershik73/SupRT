#include "pch_qt.h"
#include "attachmentmodel.h"

#include "text/formats.h"

namespace wa {
namespace {

// Значок плитки без картинки: расширение документа (как в пузыре
// документа - до четырёх букв), иначе лист.
QString glyphFor(const AttachmentRow &r)
{
    if (!r.thumb.isEmpty())
        return QString();
    if (r.kind == QLatin1String("video"))
        return QString(QChar(0x25B6));
    const int dot = r.name.lastIndexOf(QLatin1Char('.'));
    const QString ext = dot >= 0 ? r.name.mid(dot + 1).toUpper() : QString();
    if (!ext.isEmpty() && ext.size() <= 4)
        return ext;
    return QString(QChar(0xE160));     // Segoe UI Symbol: документ
}

} // namespace

AttachmentModel::AttachmentModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int AttachmentModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : rows_.size();
}

QVariant AttachmentModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= rows_.size())
        return QVariant();
    const AttachmentRow &r = rows_.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
    case NameRole:
        return r.name;
    case KeyRole:
        return r.key;
    case KindRole:
        return r.kind;
    case ThumbRole:
        return r.thumb;
    case GlyphRole:
        return glyphFor(r);
    case BusyRole:
        return !r.ready();
    case DetailRole:
        return r.kind == QLatin1String("video") && r.seconds > 0 ? text::duration(r.seconds) : QString();
    default:
        return QVariant();
    }
}

QHash<int, QByteArray> AttachmentModel::roleNames() const
{
    QHash<int, QByteArray> roles;
    roles.insert(KeyRole, "key");
    roles.insert(NameRole, "name");
    roles.insert(KindRole, "kind");
    roles.insert(ThumbRole, "thumb");
    roles.insert(GlyphRole, "glyph");
    roles.insert(BusyRole, "busy");
    roles.insert(DetailRole, "detail");
    return roles;
}

int AttachmentModel::indexOf(const QString &key) const
{
    for (int i = 0; i < rows_.size(); ++i) {
        if (rows_.at(i).key == key)
            return i;
    }
    return -1;
}

const AttachmentRow *AttachmentModel::find(const QString &key) const
{
    const int i = indexOf(key);
    return i >= 0 ? &rows_.at(i) : nullptr;
}

bool AttachmentModel::allReady() const
{
    for (int i = 0; i < rows_.size(); ++i) {
        if (!rows_.at(i).ready())
            return false;
    }
    return true;
}

void AttachmentModel::append(const AttachmentRow &row)
{
    const int at = rows_.size();
    beginInsertRows(QModelIndex(), at, at);
    rows_.append(row);
    endInsertRows();
    Q_EMIT countChanged();
}

bool AttachmentModel::update(const AttachmentRow &row)
{
    const int i = indexOf(row.key);
    if (i < 0)
        return false;
    rows_[i] = row;
    const QModelIndex at = index(i);
    Q_EMIT dataChanged(at, at, QVector<int>() << ThumbRole << GlyphRole << BusyRole << DetailRole);
    return true;
}

bool AttachmentModel::remove(const QString &key)
{
    const int i = indexOf(key);
    if (i < 0)
        return false;
    beginRemoveRows(QModelIndex(), i, i);
    rows_.remove(i);
    endRemoveRows();
    Q_EMIT countChanged();
    return true;
}

void AttachmentModel::clear()
{
    if (rows_.isEmpty())
        return;
    // Полос больше двух десятков файлов не бывает почти никогда, но и тогда -
    // кусками меньше порога моста (удаление >= 24 строк - сброс).
    while (!rows_.isEmpty()) {
        const int n = qMin(23, rows_.size());
        beginRemoveRows(QModelIndex(), rows_.size() - n, rows_.size() - 1);
        rows_.resize(rows_.size() - n);
        endRemoveRows();
    }
    Q_EMIT countChanged();
}

} // namespace wa
