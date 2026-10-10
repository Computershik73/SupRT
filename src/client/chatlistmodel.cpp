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
        roles << ChatListModel::TitleOpacityRole << ChatListModel::MutedGlyphRole
              << ChatListModel::UnreadOpacityRole;    // ui1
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

// Наибольшая строго возрастающая подпоследовательность seq (терпеливая
// раскладка, n log n): inChain[k] - входит ли в неё seq[k]; ответ - её длина.
int longestRising(const QVector<int> &seq, QVector<bool> *inChain)
{
    const int n = seq.size();
    QVector<int> tails;             // tails[len - 1] - конец (индекс в seq) цепочки длины len
    QVector<int> prev(n, -1);
    for (int k = 0; k < n; ++k) {
        int lo = 0;
        int hi = tails.size();
        while (lo < hi) {
            const int mid = (lo + hi) / 2;
            if (seq.at(tails.at(mid)) < seq.at(k))
                lo = mid + 1;
            else
                hi = mid;
        }
        if (lo > 0)
            prev[k] = tails.at(lo - 1);
        if (lo == tails.size())
            tails.append(k);
        else
            tails[lo] = k;
    }
    inChain->fill(false, n);
    for (int k = tails.isEmpty() ? -1 : tails.last(); k >= 0; k = prev.at(k))
        (*inChain)[k] = true;
    return tails.size();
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
    r.lastId = json::str(o, "lastId");
    r.lastStatus = int(json::num(o, "lastStatus"));
    r.readOnly = json::flag(o, "readOnly");
    QString preview = json::str(o, "preview");
    if (r.lastKind == QLatin1String("deleted"))
        preview = QStringLiteral("Сообщение удалено");
    else if (r.lastKind == QLatin1String("system"))
        preview = QString();
    else if (r.lastKind == QLatin1String("unsupported"))
        preview = QStringLiteral("Сообщение");
    else if (r.lastKind == QLatin1String("placeholder"))
        preview = text::placeholderText();      // ui1: скрыто от связанных устройств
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
    case UnreadOpacityRole:
        return r.muted() ? 0.5 : 1.0;   // ui1: Sup chatlistview - счётчик заглушённого бледнее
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
    roles.insert(UnreadOpacityRole, "unreadOpacity");   // ui1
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

    // На месте остаются строки, чей порядок между собой не изменился, - самая
    // длинная такая цепочка (наибольшая возрастающая подпоследовательность
    // новых мест в старом порядке). Остальные выжившие вынимаются и
    // вставляются заново: чат, ушедший на 15 мест вниз, - одна пара правок, а
    // не 15 пар соседей, поднятых каждый на место выше (их мигание, а с 24
    // правок - сброс списка).
    QHash<QString, int> place;
    for (int i = 0; i < fresh.size(); ++i)
        place.insert(fresh.at(i).jid, i);
    QVector<int> seq;           // новые места выживших строк, в старом порядке
    QVector<int> seqRow;        // их строки сейчас
    int gone = 0;
    for (int i = 0; i < rows_.size(); ++i) {
        const QHash<QString, int>::const_iterator it = place.constFind(rows_.at(i).jid);
        if (it == place.constEnd()) {
            ++gone;
        } else {
            seq.append(it.value());
            seqRow.append(i);
        }
    }
    QVector<bool> inChain;
    const int kept = longestRising(seq, &inChain);
    QVector<bool> keepRow(rows_.size(), false);
    QVector<bool> stays(fresh.size(), false);
    for (int k = 0; k < seq.size(); ++k) {
        if (inChain.at(k)) {
            keepRow[seqRow.at(k)] = true;
            stays[seq.at(k)] = true;
        }
    }
    const int edits = gone + (seq.size() - kept) + (fresh.size() - kept);

    if (rows_.isEmpty() || edits >= int(kBulkChangeThreshold)) {
        const int oldCount = rows_.size();
        beginResetModel();
        rows_ = fresh;
        endResetModel();
        if (oldCount != rows_.size())
            Q_EMIT countChanged();
        return;
    }

    // Сначала вынуть ушедшие и сдвинувшиеся (снизу вверх), потом вставить их
    // по порядку: оставшиеся уже стоят друг за другом как надо.
    for (int i = rows_.size() - 1; i >= 0; --i) {
        if (!keepRow.at(i))
            removeAt(i);
    }
    for (int i = 0; i < fresh.size(); ++i) {
        if (stays.at(i))
            updateAt(i, fresh.at(i));
        else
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
