#include "pch_qt.h"
#include "chatlistmodel.h"

#include <QtCore/QDateTime>
#include <QtCore/QSet>
#include <QtCore/QStringList>

#include "avatarcache.h"
#include "json/jsonread.h"
#include "text/formats.h"
#include "text/names.h"

namespace wa {
namespace {

// Силуэт на сером квадрате без аватарки (Segoe UI Symbol): группа, человек.
const ushort kGroupGlyph = 0xE125;
const ushort kPersonGlyph = 0xE13D;
const ushort kPinGlyph = 0xE141;
const ushort kMuteGlyph = 0xE198;

QVector<int> changedRoles(const ChatRow &a, const ChatRow &b)
{
    QVector<int> roles;
    if (a.title != b.title)
        roles << ChatListModel::TitleRole;
    if (a.muted() != b.muted())
        roles << ChatListModel::TitleOpacityRole << ChatListModel::MutedGlyphRole;
    if (a.ts != b.ts)
        roles << ChatListModel::TimeRole;
    if (a.preview != b.preview || a.lastSender != b.lastSender || a.lastKind != b.lastKind
        || a.typing != b.typing || a.lastFromMe != b.lastFromMe || a.lastStatus != b.lastStatus)
        roles << ChatListModel::PreviewTextRole;
    if (a.unread != b.unread)
        roles << ChatListModel::PreviewUnreadRole << ChatListModel::PreviewOpacityRole
              << ChatListModel::UnreadTextRole;
    if (a.pinned != b.pinned)
        roles << ChatListModel::PinnedGlyphRole;
    if (a.group != b.group)
        roles << ChatListModel::PlaceholderRole;
    return roles;
}

} // namespace

// ----- ChatRow -----

ChatRow::ChatRow()
    : group(false)
    , pinned(false)
    , archived(false)
    , lastFromMe(false)
    , readOnly(false)
    , unread(0)
    , lastStatus(0)
    , ts(0)
    , mutedUntil(0)
{
}

ChatRow ChatRow::fromJson(const QJsonObject &o)
{
    ChatRow r;
    r.jid = json::str(o, "jid");
    r.group = json::flag(o, "group");
    r.title = json::str(o, "title");
    r.ts = json::num(o, "ts");
    r.unread = int(json::num(o, "unread"));
    r.pinned = json::flag(o, "pinned");
    r.archived = json::flag(o, "archived");
    r.mutedUntil = json::num(o, "mutedUntil");
    r.lastFromMe = json::flag(o, "lastFromMe");
    r.lastSender = json::str(o, "lastSender");
    r.lastKind = json::str(o, "lastKind");
    r.lastStatus = int(json::num(o, "lastStatus"));
    r.readOnly = json::flag(o, "readOnly");
    QString preview = json::str(o, "preview");
    if (r.lastKind == QLatin1String("deleted"))
        preview = QStringLiteral("Сообщение удалено");
    else if (r.lastKind == QLatin1String("system"))
        preview = QString();
    else if (r.lastKind == QLatin1String("unsupported"))
        preview = QStringLiteral("Сообщение");
    // Одной строкой: перевод строки иначе растягивал строку списка.
    r.preview = text::oneLine(preview);
    text::Names::remember(r.jid, r.title);
    return r;
}

bool ChatRow::muted() const
{
    return mutedUntil != 0 && (mutedUntil < 0 || mutedUntil > QDateTime::currentMSecsSinceEpoch());
}

// ----- ChatListModel -----

ChatListModel::ChatListModel(AvatarCache *avatars, QObject *parent)
    : QAbstractListModel(parent)
    , avatars_(avatars)
{
    connect(avatars_, &AvatarCache::changed, this, &ChatListModel::onAvatar);
}

int ChatListModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : rows_.size();
}

QString ChatListModel::previewText(const ChatRow &r)
{
    if (!r.typing.isEmpty())
        return r.typing;
    if (r.preview.isEmpty())
        return QString();
    // Галочки - у своего последнего сообщения; у служебного - нет, его никто не отправлял.
    QString out;
    if (r.lastFromMe && r.lastKind != QLatin1String("system"))
        out = text::ticksFor(r.lastStatus) + QLatin1Char(' ');
    // «Иван: » перед чужим сообщением в группе.
    if (!r.lastFromMe && r.group && !r.lastSender.isEmpty())
        out += r.lastSender + QStringLiteral(": ");
    return out + r.preview;
}

QVariant ChatListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= rows_.size())
        return QVariant();
    const ChatRow &r = rows_.at(index.row());
    switch (role) {
    case Qt::DisplayRole:           // имя строки для экранного диктора и UI Automation
    case TitleRole:
        return r.title;
    case JidRole:
        return r.jid;
    case TitleOpacityRole:
        return r.muted() ? 0.6 : 1.0;   // заглушённые - приглушённым названием, как в Lovit
    case TimeRole:
        return text::chatTime(r.ts);
    case PreviewTextRole:
        return previewText(r);
    case PreviewUnreadRole:
        return r.unread != 0;
    case PreviewOpacityRole:
        return r.unread != 0 ? 1.0 : 0.6;
    case UnreadTextRole:
        return r.unread > 0 ? QString::number(r.unread) : QString();
    case PinnedGlyphRole:
        return r.pinned ? QString(QChar(kPinGlyph)) : QString();
    case MutedGlyphRole:
        return r.muted() ? QString(QChar(kMuteGlyph)) : QString();
    case PlaceholderRole:
        return QString(QChar(r.group ? kGroupGlyph : kPersonGlyph));
    case AvatarRole:
        return avatars_->path(r.jid);
    default:
        return QVariant();
    }
}

QHash<int, QByteArray> ChatListModel::roleNames() const
{
    QHash<int, QByteArray> roles;
    roles.insert(JidRole, "jid");
    roles.insert(TitleRole, "title");
    roles.insert(TitleOpacityRole, "titleOpacity");
    roles.insert(TimeRole, "time");
    roles.insert(PreviewTextRole, "previewText");
    roles.insert(PreviewUnreadRole, "previewUnread");
    roles.insert(PreviewOpacityRole, "previewOpacity");
    roles.insert(UnreadTextRole, "unreadText");
    roles.insert(PinnedGlyphRole, "pinnedGlyph");
    roles.insert(MutedGlyphRole, "mutedGlyph");
    roles.insert(PlaceholderRole, "placeholder");
    roles.insert(AvatarRole, "avatar");
    return roles;
}

int ChatListModel::indexOf(const QString &jid) const
{
    for (int i = 0; i < rows_.size(); ++i) {
        if (rows_.at(i).jid == jid)
            return i;
    }
    return -1;
}

const ChatRow *ChatListModel::find(const QString &jid) const
{
    const int i = indexOf(jid);
    return i >= 0 ? &rows_.at(i) : nullptr;
}

QString ChatListModel::jidAt(int row) const
{
    return row >= 0 && row < rows_.size() ? rows_.at(row).jid : QString();
}

int ChatListModel::unreadUnmuted() const
{
    int n = 0;
    for (int i = 0; i < rows_.size(); ++i) {
        if (rows_.at(i).unread != 0 && !rows_.at(i).muted())
            ++n;
    }
    return n;
}

bool ChatListModel::before(const ChatRow &a, const ChatRow &b)
{
    if (a.pinned != b.pinned)
        return a.pinned;
    return a.ts >= b.ts;
}

void ChatListModel::merge(const QVector<ChatRow> &incoming)
{
    // «Печатает…» переживает перечитывание.
    QVector<ChatRow> fresh = incoming;
    for (int i = 0; i < fresh.size(); ++i) {
        if (const ChatRow *old = find(fresh.at(i).jid))
            fresh[i].typing = old->typing;
    }

    // Сколько правок понадобится - сначала на одних jid.
    QSet<QString> keep;
    for (int i = 0; i < fresh.size(); ++i)
        keep.insert(fresh.at(i).jid);
    QStringList order;
    for (int i = 0; i < rows_.size(); ++i)
        order.append(rows_.at(i).jid);
    int edits = 0;
    for (int i = order.size() - 1; i >= 0; --i) {
        if (!keep.contains(order.at(i))) {
            order.removeAt(i);
            ++edits;
        }
    }
    for (int i = 0; i < fresh.size(); ++i) {
        const int at = order.indexOf(fresh.at(i).jid, i);
        if (at == i)
            continue;
        if (at > i) {
            order.removeAt(at);
            ++edits;
        }
        order.insert(i, fresh.at(i).jid);
        ++edits;
    }

    if (rows_.isEmpty() || edits >= int(kBulkChangeThreshold)) {
        const int oldCount = rows_.size();
        beginResetModel();
        rows_ = fresh;
        endResetModel();
        if (oldCount != rows_.size())
            Q_EMIT countChanged();
        return;
    }

    for (int i = rows_.size() - 1; i >= 0; --i) {
        if (!keep.contains(rows_.at(i).jid))
            removeAt(i);
    }
    for (int i = 0; i < fresh.size(); ++i) {
        int at = -1;
        for (int j = i; j < rows_.size(); ++j) {
            if (rows_.at(j).jid == fresh.at(i).jid) {
                at = j;
                break;
            }
        }
        if (at == i) {
            updateAt(i, fresh.at(i));
            continue;
        }
        if (at > i)
            removeAt(at);
        insertAt(i, fresh.at(i));
    }
}

void ChatListModel::upsert(const ChatRow &incoming)
{
    ChatRow row = incoming;
    const int old = indexOf(row.jid);
    if (old >= 0)
        row.typing = rows_.at(old).typing;
    // Место среди остальных - как будто старой строки уже нет.
    int place = 0;
    for (int i = 0; i < rows_.size(); ++i) {
        if (i == old)
            continue;
        if (before(rows_.at(i), row))
            ++place;
        else
            break;
    }
    if (old < 0) {
        insertAt(place, row);
        return;
    }
    if (place == old) {
        updateAt(old, row);
        return;
    }
    removeAt(old);
    insertAt(place, row);
}

void ChatListModel::remove(const QString &jid)
{
    const int i = indexOf(jid);
    if (i >= 0)
        removeAt(i);
}

void ChatListModel::setTyping(const QString &jid, const QString &text)
{
    const int i = indexOf(jid);
    if (i < 0 || rows_.at(i).typing == text)
        return;
    rows_[i].typing = text;
    const QModelIndex at = index(i);
    Q_EMIT dataChanged(at, at, QVector<int>() << PreviewTextRole);
}

void ChatListModel::setUnread(const QString &jid, int unread)
{
    const int i = indexOf(jid);
    if (i < 0)
        return;
    ChatRow row = rows_.at(i);
    row.unread = unread;
    updateAt(i, row);
}

void ChatListModel::onAvatar(const QString &jid)
{
    const int i = indexOf(jid);
    if (i < 0)
        return;
    const QModelIndex at = index(i);
    Q_EMIT dataChanged(at, at, QVector<int>() << AvatarRole);
}

void ChatListModel::insertAt(int row, const ChatRow &value)
{
    beginInsertRows(QModelIndex(), row, row);
    rows_.insert(row, value);
    endInsertRows();
    Q_EMIT countChanged();
}

void ChatListModel::removeAt(int row)
{
    beginRemoveRows(QModelIndex(), row, row);
    rows_.remove(row);
    endRemoveRows();
    Q_EMIT countChanged();
}

void ChatListModel::updateAt(int row, const ChatRow &value)
{
    const QVector<int> roles = changedRoles(rows_.at(row), value);
    rows_[row] = value;
    if (roles.isEmpty())
        return;
    const QModelIndex at = index(row);
    Q_EMIT dataChanged(at, at, roles);
}

} // namespace wa
