#include "pch_qt.h"
#include "chatmediamodel.h"

#include <QtCore/QRegularExpression>

#include "messagemodel.h"
#include "json/jsonread.h"
#include "log/log.h"
#include "text/formats.h"
#include "text/names.h"
#include "wa/waclient.h"

namespace wa {
namespace {

// Значки строк галереи (Segoe UI Symbol): лист, микрофон, ноты, ссылка.
const ushort kDocumentGlyph = 0xE160;
const ushort kVoiceGlyph = 0xE1D6;
const ushort kAudioGlyph = 0xE189;
const ushort kLinkGlyph = 0xE167;

// Sup chatmediamodel.cpp firstLink: "(https?://|www\.)\S+".
const QRegularExpression kFirstLink(QStringLiteral("(https?://|www\\.)\\S+"),
                                    QRegularExpression::CaseInsensitiveOption);

QString dateText(qint64 ts)
{
    return ts > 0 ? text::fromUnix(ts).toString(QStringLiteral("dd.MM.yyyy")) : QString();
}

QString joinParts(const QStringList &parts)
{
    QStringList kept;
    for (int i = 0; i < parts.size(); ++i) {
        if (!parts.at(i).isEmpty())
            kept << parts.at(i);
    }
    return kept.join(QStringLiteral(" · "));
}

// Новее ли a, чем b (строки - от новых к старым): по времени, в одной
// секунде - по приходу (seq, как хранилище ядра); о строке без seq
// неизвестно - она новее всех своей секунды (живое новое).
bool newer(const MediaItem &a, const MediaItem &b)
{
    if (a.ts != b.ts)
        return a.ts > b.ts;
    return a.seq > 0 && b.seq > 0 && a.seq > b.seq;
}

} // namespace

// ----- MediaItem -----

MediaItem::MediaItem()
    : fromMe(false)
    , ts(0)
    , seq(0)
    , size(0)
    , seconds(0)
    , width(0)
    , height(0)
    , busy(false)
    , failed(false)
    , version(0)
{
}

MediaItem MediaItem::fromJson(const QJsonObject &o)
{
    MediaItem m;
    m.chat = json::str(o, "chat");
    m.id = json::str(o, "id");
    m.kind = json::str(o, "kind");
    m.fromMe = json::flag(o, "fromMe");
    m.sender = json::str(o, "sender");
    m.senderName = json::str(o, "senderName");
    m.ts = json::num(o, "ts");
    m.seq = json::num(o, "seq");
    m.text = json::str(o, "text");
    if (json::has(o, "media")) {
        const QJsonObject media = json::obj(o, "media");
        m.fileName = json::str(media, "fileName");
        m.mime = json::str(media, "mime");
        m.size = json::num(media, "size");
        m.seconds = json::num(media, "seconds");
        m.width = int(json::num(media, "width"));
        m.height = int(json::num(media, "height"));
        if (json::has(media, "thumb"))
            m.thumb = QByteArray::fromBase64(json::str(media, "thumb").toLatin1());
        m.path = json::str(media, "path");
    }
    m.version = MessageModel::nextVersion();
    return m;
}

bool MediaItem::isVideo() const
{
    return kind == QLatin1String("video") || kind == QLatin1String("gif") || kind == QLatin1String("ptv");
}

bool MediaItem::isVisual() const
{
    return kind == QLatin1String("image") || isVideo();
}

QString MediaItem::link() const
{
    const QRegularExpressionMatch m = kFirstLink.match(text);
    if (!m.hasMatch())
        return QString();
    const QString found = m.captured(0);
    return found.startsWith(QLatin1String("www."), Qt::CaseInsensitive) ? QStringLiteral("http://") + found : found;
}

bool MediaItem::isOpus() const
{
    return opusAudio(kind, mime);
}

QString MediaItem::who() const
{
    if (fromMe)
        return QStringLiteral("Вы");
    if (!senderName.isEmpty())
        return senderName;
    return text::Names::get(sender.isEmpty() ? chat : sender);
}

// ----- ChatMediaModel -----

ChatMediaModel::ChatMediaModel(WaClient *client, const QString &chat, const QString &kind, QObject *parent)
    : QAbstractListModel(parent)
    , client_(client)
    , chat_(chat)
    , kind_(kind)
    , loading_(false)
    , loaded_(false)
    , hasMore_(true)
    , all_(false)
{
    connect(client_, &WaClient::messageReceived, this,
            [this](const QString &c, const QJsonObject &m, bool) { onMessage(c, m); });
    connect(client_, &WaClient::messageUpdated, this, &ChatMediaModel::onUpdated);
    connect(client_, &WaClient::messageDeleted, this, &ChatMediaModel::onDeleted);
}

int ChatMediaModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : rows_.size();
}

QVariant ChatMediaModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= rows_.size())
        return QVariant();
    const MediaItem &m = rows_.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
    case TitleRole: {
        if (m.kind == QLatin1String("document"))
            return !m.fileName.isEmpty() ? m.fileName : !m.text.isEmpty() ? m.text : QStringLiteral("Документ");
        if (m.kind == QLatin1String("ptt"))
            return QStringLiteral("Голосовое сообщение");
        if (m.kind == QLatin1String("audio"))
            return m.fileName.isEmpty() ? QStringLiteral("Аудио") : m.fileName;
        if (m.kind == QLatin1String("text"))
            return m.link();
        return text::kindLabel(m.kind);
    }
    case IdRole:
        return m.id;
    case KindRole:
        return m.kind;
    case DetailRole: {
        QStringList parts;
        parts << dateText(m.ts);
        if (m.kind == QLatin1String("text")) {
            const QString line = text::oneLine(m.text);
            if (line != m.link())
                parts << line;
        } else {
            if (m.seconds > 0 && (m.kind == QLatin1String("audio") || m.kind == QLatin1String("ptt")))
                parts << text::duration(m.seconds);
            parts << text::size(m.size);
        }
        if (m.busy)
            parts << QStringLiteral("качается…");
        else if (m.failed)
            parts << QStringLiteral("не скачалось");
        return joinParts(parts);
    }
    case LinkRole:
        return m.link();
    case GlyphRole:
        if (m.kind == QLatin1String("text"))
            return QString(QChar(kLinkGlyph));
        if (m.kind == QLatin1String("ptt"))
            return QString(QChar(kVoiceGlyph));
        if (m.kind == QLatin1String("audio"))
            return QString(QChar(kAudioGlyph));
        return QString(QChar(kDocumentGlyph));
    case DurationRole:
        if (m.kind == QLatin1String("gif"))
            return QStringLiteral("GIF");
        return m.isVideo() && m.seconds > 0 ? text::duration(m.seconds) : QString();
    case WhoRole:
        return m.who();
    case StampRole:
        return text::stamp(m.ts);
    case VersionRole:
        return m.version;
    case BusyRole:
        return m.busy;
    case FailedRole:
        return m.failed;
    case ModelRole:
        return QVariant::fromValue(static_cast<QObject *>(const_cast<ChatMediaModel *>(this)));
    default:
        return QVariant();
    }
}

QHash<int, QByteArray> ChatMediaModel::roleNames() const
{
    QHash<int, QByteArray> roles;
    roles.insert(IdRole, "id");
    roles.insert(KindRole, "kind");
    roles.insert(TitleRole, "title");
    roles.insert(DetailRole, "detail");
    roles.insert(LinkRole, "link");
    roles.insert(GlyphRole, "glyph");
    roles.insert(DurationRole, "duration");
    roles.insert(WhoRole, "who");
    roles.insert(StampRole, "stamp");
    roles.insert(VersionRole, "version");
    roles.insert(BusyRole, "busy");
    roles.insert(FailedRole, "failed");
    roles.insert(ModelRole, "model");
    return roles;
}

int ChatMediaModel::indexOf(const QString &id) const
{
    for (int i = 0; i < rows_.size(); ++i) {
        if (rows_.at(i).id == id)
            return i;
    }
    return -1;
}

const MediaItem *ChatMediaModel::find(const QString &id) const
{
    const int i = indexOf(id);
    return i >= 0 ? &rows_.at(i) : nullptr;
}

bool ChatMediaModel::matches(const QString &kind, const QJsonObject &message)
{
    const QString k = json::str(message, "kind");
    if (kind == QLatin1String("photos"))
        return k == QLatin1String("image");
    if (kind == QLatin1String("videos"))
        return k == QLatin1String("video") || k == QLatin1String("gif") || k == QLatin1String("ptv");
    if (kind == QLatin1String("files"))
        return k == QLatin1String("document");
    if (kind == QLatin1String("audio"))
        return k == QLatin1String("audio") || k == QLatin1String("ptt");
    if (kind == QLatin1String("links")) {
        // Как ядро: LIKE '%http://%' и т. п. (LIKE без учёта регистра).
        const QString t = json::str(message, "text");
        return k == QLatin1String("text")
            && (t.contains(QLatin1String("http://"), Qt::CaseInsensitive)
                || t.contains(QLatin1String("https://"), Qt::CaseInsensitive)
                || t.contains(QLatin1String("www."), Qt::CaseInsensitive));
    }
    // media: фото и видео вместе (стрелки просмотра).
    return k == QLatin1String("image") || k == QLatin1String("video") || k == QLatin1String("gif");
}

void ChatMediaModel::load()
{
    if (loaded_ || loading_)
        return;
    fetch();
}

void ChatMediaModel::loadMore()
{
    if (!loaded_ || loading_ || !hasMore_)
        return;
    fetch();
}

void ChatMediaModel::loadUntil(const QString &id)
{
    until_ = id;
    if (indexOf(id) >= 0 || (loaded_ && !hasMore_)) {
        until_.clear();
        Q_EMIT pageLoaded();
        return;
    }
    if (!loading_)
        fetch();
}

void ChatMediaModel::loadAll()
{
    all_ = true;
    if (!loading_ && hasMore_)
        fetch();
}

void ChatMediaModel::fetch()
{
    if (loading_ || !hasMore_)
        return;
    setLoading(true);
    const qint64 beforeTs = rows_.isEmpty() ? 0 : rows_.last().ts;
    const QString beforeId = rows_.isEmpty() ? QString() : rows_.last().id;
    ChatMediaModel *self = this;
    client_->getChatMedia(chat_, kind_, beforeTs, beforeId, kPage, this, [self](const Reply &r) {
        self->loaded_ = true;
        if (!r.ok) {
            Log::fail(QStringLiteral("chat"), QStringLiteral("медиа чата"), r.error);
            self->until_.clear();
            self->all_ = false;
            self->setLoading(false);
            Q_EMIT self->pageLoaded();
            return;
        }
        const QJsonArray page = r.array();
        self->append(page);
        self->hasMore_ = page.size() >= int(kPage) && self->rows_.size() < int(kMaxRows);
        self->setLoading(false);
        // Дальше, если ждём определённое или всё.
        const bool waiting = !self->until_.isEmpty() && self->indexOf(self->until_) < 0;
        if (!waiting)
            self->until_.clear();
        if ((waiting || self->all_) && self->hasMore_) {
            self->fetch();
            return;
        }
        self->all_ = false;
        self->until_.clear();
        Q_EMIT self->pageLoaded();
    });
}

void ChatMediaModel::append(const QJsonArray &newestFirst)
{
    QVector<MediaItem> page;
    page.reserve(newestFirst.size());
    for (int i = 0; i < newestFirst.size(); ++i) {
        const MediaItem m = MediaItem::fromJson(newestFirst.at(i).toObject());
        if (m.id.isEmpty() || indexOf(m.id) >= 0)
            continue;
        page.append(m);
    }
    if (page.isEmpty())
        return;
    // Кусками меньше порога моста: вставка 24 строк и больше сбросила бы список.
    int at = 0;
    while (at < page.size()) {
        const int n = qMin(int(kChunkRows), page.size() - at);
        beginInsertRows(QModelIndex(), rows_.size(), rows_.size() + n - 1);
        for (int k = 0; k < n; ++k)
            rows_.append(page.at(at + k));
        endInsertRows();
        at += n;
    }
    Q_EMIT countChanged();
}

void ChatMediaModel::insertTop(const MediaItem &item)
{
    // На своё место среди загруженных (обычно - самое новое, сверху).
    int place = 0;
    while (place < rows_.size() && newer(rows_.at(place), item))
        ++place;
    if (place == rows_.size() && hasMore_ && !rows_.isEmpty())
        return;     // старше загруженного: придёт со страницами
    beginInsertRows(QModelIndex(), place, place);
    rows_.insert(place, item);
    endInsertRows();
    Q_EMIT countChanged();
    if (rows_.size() == 1)
        Q_EMIT loadingChanged();    // «пусто» больше не показывать
}

void ChatMediaModel::removeAt(int row)
{
    beginRemoveRows(QModelIndex(), row, row);
    rows_.remove(row);
    endRemoveRows();
    Q_EMIT countChanged();
    if (rows_.isEmpty())
        Q_EMIT loadingChanged();
}

void ChatMediaModel::onMessage(const QString &chat, const QJsonObject &message)
{
    if (chat != chat_ || !loaded_ || !matches(kind_, message))
        return;
    const MediaItem item = MediaItem::fromJson(message);
    if (item.id.isEmpty() || indexOf(item.id) >= 0)
        return;
    insertTop(item);
}

void ChatMediaModel::onUpdated(const QString &chat, const QJsonObject &message)
{
    if (chat != chat_)
        return;
    const QString id = json::str(message, "id");
    const int i = indexOf(id);
    if (i < 0) {
        onMessage(chat, message);
        return;
    }
    if (!matches(kind_, message)) {
        removeAt(i);    // удалено у всех (или стало не тем видом)
        return;
    }
    MediaItem fresh = MediaItem::fromJson(message);
    const MediaItem &old = rows_.at(i);
    if (fresh.path.isEmpty())
        fresh.path = old.path;
    if (fresh.seq == 0)
        fresh.seq = old.seq;
    fresh.busy = old.busy;
    fresh.failed = old.failed && fresh.path.isEmpty();
    rows_[i] = fresh;
    changed(i, QVector<int>() << Qt::DisplayRole << TitleRole << DetailRole << LinkRole << DurationRole
                              << WhoRole << VersionRole << FailedRole);
}

void ChatMediaModel::onDeleted(const QString &chat, const QString &id)
{
    if (chat != chat_)
        return;
    const int i = indexOf(id);
    if (i >= 0)
        removeAt(i);
}

void ChatMediaModel::setMediaPath(const QString &id, const QString &path)
{
    const int i = indexOf(id);
    if (i < 0 || rows_.at(i).path == path)
        return;
    rows_[i].path = path;
    rows_[i].failed = false;
    rows_[i].version = MessageModel::nextVersion();
    changed(i, QVector<int>() << VersionRole << FailedRole << DetailRole);
}

void ChatMediaModel::setBusy(const QString &id, bool busy)
{
    const int i = indexOf(id);
    if (i < 0 || rows_.at(i).busy == busy)
        return;
    rows_[i].busy = busy;
    changed(i, QVector<int>() << BusyRole << DetailRole);
}

void ChatMediaModel::setFailed(const QString &id, bool failed)
{
    const int i = indexOf(id);
    if (i < 0 || rows_.at(i).failed == failed)
        return;
    rows_[i].failed = failed;
    changed(i, QVector<int>() << FailedRole << DetailRole);
}

void ChatMediaModel::changed(int row, const QVector<int> &roles)
{
    const QModelIndex at = index(row);
    Q_EMIT dataChanged(at, at, roles);
}

void ChatMediaModel::setLoading(bool value)
{
    if (value == loading_)
        return;
    loading_ = value;
    Q_EMIT loadingChanged();
}

} // namespace wa
