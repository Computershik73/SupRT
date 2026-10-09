#include "pch_qt.h"
#include "messagemodel.h"

#include <QtCore/QDateTime>

#include "json/jsonread.h"
#include "text/formats.h"
#include "text/markup.h"
#include "text/names.h"

namespace wa {
namespace {

// Один счётчик на всё приложение (только поток окна): у двух разных
// сообщений одинаковых номеров не бывает, и пузырь в переиспользованном
// контейнере видит смену всегда.
int g_version = 0;

qint64 nowSeconds()
{
    return QDateTime::currentMSecsSinceEpoch() / 1000;
}

// Признаки строки по предыдущей (ChatPage.Refresh в C#).
void flagsFor(const MessageRow &m, const MessageRow *prev, bool group, bool *showDay, bool *showSender)
{
    *showDay = prev == nullptr || prev->day() != m.day();
    *showSender = group && !m.fromMe
                  && (prev == nullptr || *showDay || prev->fromMe || prev->sender != m.sender || prev->isSystem());
}

// Признаки всех строк подряд, первая - без предыдущей.
void setFlags(QVector<MessageRow> *rows, bool group)
{
    for (int i = 0; i < rows->size(); ++i) {
        bool day = false;
        bool sender = false;
        flagsFor(rows->at(i), i > 0 ? &rows->at(i - 1) : nullptr, group, &day, &sender);
        (*rows)[i].showDay = day;
        (*rows)[i].showSender = sender;
    }
}

} // namespace

// ----- MessageRow -----

MessageRow::MessageRow()
    : fromMe(false)
    , ts(0)
    , status(0)
    , forwarded(false)
    , edited(false)
    , viewOnce(false)
    , hasMedia(false)
    , width(0)
    , height(0)
    , seconds(0)
    , size(0)
    , animated(false)
    , lottie(false)
    , showDay(false)
    , showSender(false)
    , playing(false)
    , busy(false)
    , version(0)
{
}

MessageRow MessageRow::fromJson(const QJsonObject &o)
{
    MessageRow r;
    r.raw = o;
    r.chat = json::str(o, "chat");
    r.id = json::str(o, "id");
    r.fromMe = json::flag(o, "fromMe");
    r.sender = json::str(o, "sender");
    r.senderName = json::str(o, "senderName");
    if (!r.sender.isEmpty())
        text::Names::remember(r.sender, r.senderName);
    r.ts = json::num(o, "ts");
    r.kind = json::str(o, "kind");
    r.text = json::str(o, "text");
    r.status = int(json::num(o, "status"));
    r.forwarded = json::flag(o, "forwarded");
    r.edited = json::flag(o, "edited");
    r.viewOnce = json::flag(o, "viewOnce");

    if (json::has(o, "quoted")) {
        const QJsonObject q = json::obj(o, "quoted");
        r.quotedId = json::str(q, "id");
        r.quotedSenderName = json::has(q, "senderName") ? json::str(q, "senderName")
                           : json::has(q, "sender") ? text::Names::get(json::str(q, "sender"))
                           : QString();
        r.quotedText = json::str(q, "text");
        r.quotedKind = json::str(q, "kind");
    }

    if (json::has(o, "media")) {
        const QJsonObject m = json::obj(o, "media");
        r.hasMedia = true;
        r.mime = json::str(m, "mime");
        r.width = int(json::num(m, "width"));
        r.height = int(json::num(m, "height"));
        r.seconds = json::num(m, "seconds");
        r.size = json::num(m, "size");
        r.fileName = json::str(m, "fileName");
        r.animated = json::flag(m, "animated");
        r.lottie = json::flag(m, "lottie");
        if (json::has(m, "thumb"))
            r.thumb = QByteArray::fromBase64(json::str(m, "thumb").toLatin1());
        if (json::has(m, "waveform"))
            r.waveform = QByteArray::fromBase64(json::str(m, "waveform").toLatin1());
        r.mediaPath = json::str(m, "path");
    }

    if (o.contains(QStringLiteral("extra")))
        r.extra = o.value(QStringLiteral("extra"));

    const QJsonArray reactions = json::arr(o, "reactions");
    for (int i = 0; i < reactions.size(); ++i) {
        const QJsonObject x = reactions.at(i).toObject();
        MessageReaction reaction;
        reaction.emoji = json::str(x, "emoji");
        reaction.count = int(json::num(x, "count"));
        reaction.mine = json::flag(x, "mine");
        r.reactions.append(reaction);
    }

    r.version = MessageModel::nextVersion();
    return r;
}

void MessageRow::update(const QJsonObject &o)
{
    MessageRow fresh = fromJson(o);
    if (fresh.mediaPath.isEmpty())
        fresh.mediaPath = mediaPath;
    fresh.showDay = showDay;
    fresh.showSender = showSender;
    fresh.playing = playing;
    fresh.busy = busy;
    *this = fresh;
}

QDate MessageRow::day() const
{
    return text::fromUnix(ts).date();
}

bool MessageRow::canReply() const
{
    return kind != QLatin1String("system") && kind != QLatin1String("deleted");
}

bool MessageRow::canEdit() const
{
    return fromMe && kind == QLatin1String("text") && nowSeconds() - ts < 15 * 60;
}

bool MessageRow::canDeleteForEveryone() const
{
    return fromMe && kind != QLatin1String("deleted") && kind != QLatin1String("system")
           && nowSeconds() - ts < 2 * 24 * 3600;
}

QString MessageRow::myReaction() const
{
    for (int i = 0; i < reactions.size(); ++i) {
        if (reactions.at(i).mine)
            return reactions.at(i).emoji;
    }
    return QString();
}

QJsonObject MessageRow::extraObject() const
{
    return extra.isObject() ? extra.toObject() : QJsonObject();
}

// ----- MessageModel -----

MessageModel::MessageModel(QObject *parent)
    : QAbstractListModel(parent)
    , group_(false)
{
}

int MessageModel::nextVersion()
{
    return ++g_version;
}

int MessageModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : rows_.size();
}

QVariant MessageModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= rows_.size())
        return QVariant();
    const MessageRow &m = rows_.at(index.row());
    switch (role) {
    case Qt::DisplayRole: {
        // Имя строки для экранного диктора и UI Automation: кто и что.
        QString what;
        if (m.isSystem())
            what = text::system(m.extraObject(), m.sender);
        else if (m.kind == QLatin1String("deleted"))
            what = m.fromMe ? QStringLiteral("Вы удалили это сообщение") : QStringLiteral("Сообщение удалено");
        else if (m.kind == QLatin1String("call_log"))
            what = m.extraObject().value(QStringLiteral("video")).toBool() ? QStringLiteral("Видеозвонок")
                                                                           : QStringLiteral("Звонок");
        else if (m.kind == QLatin1String("group_invite"))
            what = QStringLiteral("Приглашение в группу «") + m.text + QStringLiteral("»");
        else
            what = text::quotePreview(m.kind, m.text);
        if (what.isEmpty())
            what = QStringLiteral("Сообщение");
        if (m.fromMe || m.isSystem())
            return what;
        const QString who = m.senderName.isEmpty() ? text::Names::get(m.sender.isEmpty() ? m.chat : m.sender)
                                                   : m.senderName;
        return who + QStringLiteral(": ") + what;
    }
    case IdRole:
        return m.id;
    case KindRole:
        return m.kind;
    case FromMeRole:
        return m.fromMe;
    case TextRole:
        return text::plain(m.text);
    case TimeRole:
        return text::messageTime(m.ts);
    case TicksRole:
        return m.fromMe && !m.isSystem() ? text::ticksFor(m.status) : QString();
    case ReadRole:
        return m.isRead();
    case DayRole:
        return m.showDay ? text::dayHeader(m.day()) : QString();
    case SenderRole:
        if (!m.showSender || m.fromMe || m.sender.isEmpty())
            return QString();
        return m.senderName.isEmpty() ? text::Names::get(m.sender) : m.senderName;
    case QuoteAuthorRole:
        if (m.quotedId.isEmpty())
            return QString();
        return m.quotedSenderName.isEmpty() ? QStringLiteral("Вы") : m.quotedSenderName;
    case QuoteTextRole:
        return m.quotedId.isEmpty() ? QString() : text::quotePreview(m.quotedKind, m.quotedText);
    case VersionRole:
        return m.version;
    case BusyRole:
        return m.busy;
    case PlayingRole:
        return m.playing;
    case ModelRole:
        return QVariant::fromValue(static_cast<QObject *>(const_cast<MessageModel *>(this)));
    default:
        return QVariant();
    }
}

QHash<int, QByteArray> MessageModel::roleNames() const
{
    QHash<int, QByteArray> roles;
    roles.insert(IdRole, "id");
    roles.insert(KindRole, "kind");
    roles.insert(FromMeRole, "fromMe");
    roles.insert(TextRole, "text");
    roles.insert(TimeRole, "time");
    roles.insert(TicksRole, "ticks");
    roles.insert(ReadRole, "read");
    roles.insert(DayRole, "day");
    roles.insert(SenderRole, "sender");
    roles.insert(QuoteAuthorRole, "quoteAuthor");
    roles.insert(QuoteTextRole, "quoteText");
    roles.insert(VersionRole, "version");
    roles.insert(BusyRole, "busy");
    roles.insert(PlayingRole, "playing");
    roles.insert(ModelRole, "model");
    return roles;
}

QVector<int> MessageModel::viewRoles()
{
    QVector<int> roles;
    roles << Qt::DisplayRole << KindRole << FromMeRole << TextRole << TimeRole << TicksRole << ReadRole
          << DayRole << SenderRole << QuoteAuthorRole << QuoteTextRole << VersionRole;
    return roles;
}

int MessageModel::indexOf(const QString &id) const
{
    if (id.isEmpty())
        return -1;
    // С конца: искать почти всегда свежее.
    for (int i = rows_.size() - 1; i >= 0; --i) {
        if (rows_.at(i).id == id)
            return i;
    }
    return -1;
}

const MessageRow *MessageModel::find(const QString &id) const
{
    const int i = indexOf(id);
    return i >= 0 ? &rows_.at(i) : nullptr;
}

void MessageModel::setGroup(bool group)
{
    if (group == group_)
        return;
    group_ = group;
    refresh(0, rows_.size());
}

void MessageModel::reset(const QJsonArray &newestFirst)
{
    const int before = rows_.size();
    beginResetModel();
    rows_.clear();
    rows_.reserve(newestFirst.size());
    for (int i = newestFirst.size() - 1; i >= 0; --i)
        rows_.append(MessageRow::fromJson(newestFirst.at(i).toObject()));
    setFlags(&rows_, group_);
    endResetModel();
    if (before != rows_.size())
        Q_EMIT countChanged();
}

void MessageModel::prependOlder(const QJsonArray &newestFirst)
{
    if (newestFirst.isEmpty())
        return;
    // От старых к новым, признаки - уже среди своих: над первой строкой
    // ничего нет, и пузыри строятся сразу верными, без второго прохода.
    QVector<MessageRow> older;
    older.reserve(newestFirst.size());
    for (int i = newestFirst.size() - 1; i >= 0; --i) {
        MessageRow r = MessageRow::fromJson(newestFirst.at(i).toObject());
        if (indexOf(r.id) >= 0)
            continue;       // уже есть (пришло событием, пока читали)
        older.append(r);
    }
    setFlags(&older, group_);

    // Кусками меньше порога моста: ближний к видимому - первым, каждый - в
    // начало; так видимое остаётся на месте, а список не сбрасывается.
    int end = older.size();
    while (end > 0) {
        const int start = qMax(0, end - int(kChunkRows));
        beginInsertRows(QModelIndex(), 0, end - start - 1);
        for (int i = end - 1; i >= start; --i)
            rows_.prepend(older.at(i));
        endInsertRows();
        end = start;
    }
    if (!older.isEmpty()) {
        Q_EMIT countChanged();
        refresh(older.size(), 1);   // бывшая первая строка: день и имя - по новой соседке
    }
}

int MessageModel::upsert(const QJsonObject &message)
{
    const QString id = json::str(message, "id");
    const int known = indexOf(id);
    if (known >= 0) {
        if (rows_.at(known).raw == message)
            return known;       // ответ на отправку и событие о нём - одно и то же
        rows_[known].update(message);
        changed(known, viewRoles());
        refresh(known, 2);
        return known;
    }
    MessageRow row = MessageRow::fromJson(message);
    // Обычно новое - последнее; история «догоняет» вставкой по времени.
    int place = rows_.size();
    while (place > 0 && rows_.at(place - 1).ts > row.ts)
        --place;
    flagsFor(row, place > 0 ? &rows_.at(place - 1) : nullptr, group_, &row.showDay, &row.showSender);
    beginInsertRows(QModelIndex(), place, place);
    rows_.insert(place, row);
    endInsertRows();
    Q_EMIT countChanged();
    refresh(place + 1, 1);
    return place;
}

bool MessageModel::update(const QJsonObject &message)
{
    const int i = indexOf(json::str(message, "id"));
    if (i < 0)
        return false;
    if (rows_.at(i).raw == message)
        return true;
    rows_[i].update(message);
    changed(i, viewRoles());
    refresh(i, 2);
    return true;
}

bool MessageModel::remove(const QString &id)
{
    const int i = indexOf(id);
    if (i < 0)
        return false;
    beginRemoveRows(QModelIndex(), i, i);
    rows_.remove(i);
    endRemoveRows();
    Q_EMIT countChanged();
    refresh(i, 1);
    return true;
}

void MessageModel::setBusy(const QString &id, bool busy)
{
    const int i = indexOf(id);
    if (i < 0 || rows_.at(i).busy == busy)
        return;
    rows_[i].busy = busy;
    changed(i, QVector<int>() << BusyRole);
}

void MessageModel::setPlaying(const QString &id, bool playing)
{
    const int i = indexOf(id);
    if (i < 0 || rows_.at(i).playing == playing)
        return;
    rows_[i].playing = playing;
    changed(i, QVector<int>() << PlayingRole);
}

void MessageModel::setMediaPath(const QString &id, const QString &path)
{
    const int i = indexOf(id);
    if (i < 0 || rows_.at(i).mediaPath == path)
        return;
    rows_[i].mediaPath = path;
    rows_[i].version = nextVersion();
    changed(i, QVector<int>() << VersionRole);
}

void MessageModel::refresh(int from, int count)
{
    const int end = qMin(rows_.size(), from + count);
    for (int i = qMax(0, from); i < end; ++i) {
        bool day = false;
        bool sender = false;
        flagsFor(rows_.at(i), i > 0 ? &rows_.at(i - 1) : nullptr, group_, &day, &sender);
        MessageRow &m = rows_[i];
        if (day == m.showDay && sender == m.showSender)
            continue;
        m.showDay = day;
        m.showSender = sender;
        m.version = nextVersion();
        changed(i, QVector<int>() << Qt::DisplayRole << DayRole << SenderRole << VersionRole);
    }
}

void MessageModel::changed(int row, const QVector<int> &roles)
{
    const QModelIndex at = index(row);
    Q_EMIT dataChanged(at, at, roles);
}

} // namespace wa
