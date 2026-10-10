#include "pch_qt.h"
#include "messagemodel.h"

#include <QtCore/QDateTime>

#include "avatarcache.h"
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

// ===== ui1: альбомы и аватарки авторов (Sup messageview.cpp follower,
// members, runEnd) =====

// b - продолжение альбома a: тот же album, та же сторона, тот же день.
bool sameAlbum(const MessageRow &a, const MessageRow &b)
{
    return !b.album.isEmpty() && b.album == a.album && b.fromMe == a.fromMe && b.day() == a.day();
}

bool followerAt(const QVector<MessageRow> &rows, int i)
{
    return i > 0 && i < rows.size() && sameAlbum(rows.at(i - 1), rows.at(i));
}

// Чужое сообщение в группе того же автора и дня - тот же «подряд».
bool sameAuthor(const MessageRow &a, const MessageRow &b)
{
    return !b.fromMe && !b.isSystem() && b.sender == a.sender && b.day() == a.day();
}

struct Flags {
    bool day;
    bool sender;
    bool follower;
    QStringList album;
    bool avatar;

    Flags() : day(false), sender(false), follower(false), avatar(false) {}
};

Flags flagsAt(const QVector<MessageRow> &rows, int i, bool group)
{
    Flags f;
    const MessageRow &m = rows.at(i);
    flagsFor(m, i > 0 ? &rows.at(i - 1) : nullptr, group, &f.day, &f.sender);
    f.follower = followerAt(rows, i);
    if (f.follower)
        return f;   // рисует первая строка альбома: ни имени, ни аватарки
    if (!m.album.isEmpty()) {
        QStringList ids;
        ids << m.id;
        for (int k = i + 1; k < rows.size() && followerAt(rows, k); ++k)
            ids << rows.at(k).id;
        if (ids.size() > 1)
            f.album = ids;
    }
    if (group && !m.fromMe && !m.isSystem() && !m.sender.isEmpty()) {
        int next = i + 1;
        while (next < rows.size() && followerAt(rows, next))
            ++next;     // через свой альбом
        f.avatar = next >= rows.size() || !sameAuthor(m, rows.at(next));
    }
    return f;
}

// QStringList == у Qt 5.9 идёт через stdext::checked_array_iterator, который
// новый STL объявил устаревшим (а сборка UWP считает предупреждения
// ошибками): сравнение - руками.
bool sameIds(const QStringList &a, const QStringList &b)
{
    if (a.size() != b.size())
        return false;
    for (int i = 0; i < a.size(); ++i) {
        if (a.at(i) != b.at(i))
            return false;
    }
    return true;
}

bool sameFlags(const MessageRow &m, const Flags &f)
{
    return m.showDay == f.day && m.showSender == f.sender && m.albumFollower == f.follower
        && sameIds(m.albumIds, f.album) && m.showAvatar == f.avatar;
}

void applyFlags(MessageRow *m, const Flags &f)
{
    m->showDay = f.day;
    m->showSender = f.sender;
    m->albumFollower = f.follower;
    m->albumIds = f.album;
    m->showAvatar = f.avatar;
}

// ===== /ui1 =====

// Признаки всех строк подряд, первая - без предыдущей.
void setFlags(QVector<MessageRow> *rows, bool group)
{
    for (int i = 0; i < rows->size(); ++i)
        applyFlags(&(*rows)[i], flagsAt(*rows, i, group));
}

} // namespace

bool messageBefore(const MessageRow &a, const MessageRow &b)
{
    if (a.ts != b.ts)
        return a.ts < b.ts;
    // Одна секунда: по приходу. Неизвестно, когда пришла, - после соседей
    // (как живое новое): ни перед какой строкой своей секунды не встаёт.
    return a.seq > 0 && b.seq > 0 && a.seq < b.seq;
}

bool opusAudio(const QString &kind, const QString &mime)
{
    return kind == QLatin1String("ptt") || mime.contains(QLatin1String("ogg"), Qt::CaseInsensitive)
        || mime.contains(QLatin1String("opus"), Qt::CaseInsensitive);
}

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
    , resendable(false)
    , quotedFromMe(false)
    , seq(0)
    , failed(false)
    , flash(false)
    , voicePos(-1.0)
    , albumFollower(false)
    , showAvatar(false)
    , transferDone(0)
    , transferTotal(0)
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
    r.seq = json::num(o, "seq");    // ui1: порядок прихода (rowid хранилища)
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
        r.quotedFromMe = json::flag(q, "fromMe");      // ui1
        r.quotedSender = json::str(q, "sender");       // ui1
    }
    // ui1: альбом и отказ сервера (docs/core-api.md, «Хранилище»).
    r.album = json::str(o, "album");
    r.sendError = json::str(o, "sendError");
    r.resendable = json::flag(o, "resendable");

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
    if (fresh.seq == 0)
        fresh.seq = seq;    // ui1: место строки - по приходу, правка его не меняет
    fresh.showDay = showDay;
    fresh.showSender = showSender;
    fresh.playing = playing;
    fresh.busy = busy;
    // ui1: страничное и признаки соседства (их пересчитает refreshAround).
    fresh.failed = failed && fresh.mediaPath.isEmpty();
    fresh.flash = flash;
    fresh.voicePos = voicePos;
    fresh.voiceTime = voiceTime;
    fresh.albumFollower = albumFollower;
    fresh.albumIds = albumIds;
    fresh.showAvatar = showAvatar;
    // ui2: передача идёт дальше - кроме своего, которое перестало быть «ещё
    // не ушло» (status 1 -> другой: выгружать больше нечего), и скачанного
    // (файл уже есть). Квитанции своего, пришедшего с телефона, загрузку его
    // вложения не прерывают.
    const bool sent = fresh.fromMe && status == 1 && fresh.status != 1;
    const bool over = sent || (fresh.mediaPath != mediaPath && !fresh.mediaPath.isEmpty());
    fresh.transferDone = over ? 0 : transferDone;
    fresh.transferTotal = over ? 0 : transferTotal;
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
    // ui1 (Sup actionsOf): отказанное сервером (status 0) у собеседника не
    // появилось - править нечего. «Ещё не ушло» (1) не отсекается: так ядро
    // хранит и свои сообщения из истории телефона, пришедшие без статуса.
    return fromMe && kind == QLatin1String("text") && status != 0
           && nowSeconds() - ts < text::kEditSeconds;
}

bool MessageRow::canDeleteForEveryone() const
{
    // ui1: 60 часов, как у WhatsApp (Sup kRevokeMs), и не отказанное сервером.
    return fromMe && kind != QLatin1String("deleted") && kind != QLatin1String("system") && status != 0
           && nowSeconds() - ts < text::kRevokeSeconds;
}

QString MessageRow::quoteAuthor() const
{
    // ui1: «Вы» - только когда ядро сказало, что цитата наша (quoted.fromMe):
    // автор, которого ответ не назвал, - не мы.
    if (quotedId.isEmpty())
        return QString();
    if (quotedFromMe)
        return QStringLiteral("Вы");
    if (!quotedSenderName.isEmpty())
        return quotedSenderName;
    if (!quotedSender.isEmpty())
        return text::Names::get(quotedSender);
    // Чат один на один: не мы - значит, собеседник.
    if (!chat.endsWith(QLatin1String("@g.us")))
        return text::Names::get(chat);
    return QString();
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
    , avatars_(nullptr)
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
        else if (m.kind == QLatin1String("placeholder"))
            what = text::placeholderText();     // ui1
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
        return m.quoteAuthor();     // ui1: «Вы» - только quoted.fromMe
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
    // ui1
    case FailedRole:
        return m.failed;
    case FlashRole:
        return m.flash;
    case VoicePosRole:
        return m.voicePos;
    case VoiceTimeRole:
        return m.voiceTime;
    case AvatarRole:
        // Чтение роли и есть запрос аватарки (как в списке чатов).
        return m.showAvatar && avatars_ ? avatars_->path(m.sender) : QString();
    // ui2
    case ProgressRole:
        return progressAt(index.row());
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
    // ui1
    roles.insert(FailedRole, "failed");
    roles.insert(FlashRole, "flash");
    roles.insert(VoicePosRole, "voicePos");
    roles.insert(VoiceTimeRole, "voiceTime");
    roles.insert(AvatarRole, "avatar");
    roles.insert(ProgressRole, "progress");     // ui2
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
        // Бывшая первая строка: день и имя - по новой соседке (ui1: и альбом,
        // и аватарка последней из старших - по бывшей первой).
        refreshAround(older.size());
    }
}

int MessageModel::upsert(const QJsonObject &message)
{
    const QString id = json::str(message, "id");
    const int known = indexOf(id);
    if (known >= 0) {
        if (rows_.at(known).raw == message)
            return known;       // ответ на отправку и событие о нём - одно и то же
        const bool moving = rows_.at(known).transferring();     // ui2
        rows_[known].update(message);
        changed(known, viewRoles());
        if (moving != rows_.at(known).transferring())
            progressChanged(known);
        refreshAround(known);
        touchAlbumLead(known);
        return known;
    }
    MessageRow row = MessageRow::fromJson(message);
    // Обычно новое - последнее; история «догоняет» вставкой по времени (ui1:
    // при равном времени - по приходу, как ORDER BY ts, rowid хранилища).
    int place = rows_.size();
    while (place > 0 && messageBefore(row, rows_.at(place - 1)))
        --place;
    beginInsertRows(QModelIndex(), place, place);
    rows_.insert(place, row);
    // Признаки - до конца вставки: мост читает строку сразу.
    applyFlags(&rows_[place], flagsAt(rows_, place, group_));
    endInsertRows();
    Q_EMIT countChanged();
    refreshAround(place);
    return place;
}

bool MessageModel::update(const QJsonObject &message)
{
    const int i = indexOf(json::str(message, "id"));
    if (i < 0)
        return false;
    if (rows_.at(i).raw == message)
        return true;
    const bool moving = rows_.at(i).transferring();     // ui2
    rows_[i].update(message);
    changed(i, viewRoles());
    if (moving != rows_.at(i).transferring())
        progressChanged(i);
    refreshAround(i);
    touchAlbumLead(i);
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
    // ui1: соседи сверху и снизу (альбом мог потерять строку, аватарка -
    // перейти к предыдущему пузырю автора).
    refreshAround(qMin(i, rows_.size() - 1));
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
    rows_[i].failed = false;    // ui1: скачалось - «повторить» не нужно
    rows_[i].version = nextVersion();
    // ui2: скачано - передачи больше нет (её конец мог и не дойти).
    const bool moving = rows_.at(i).transferring();
    rows_[i].transferDone = 0;
    rows_[i].transferTotal = 0;
    changed(i, QVector<int>() << VersionRole << FailedRole);
    if (moving)
        progressChanged(i);
    touchAlbumLead(i);          // ui1: фото альбома рисует его первая строка
}

void MessageModel::refresh(int from, int count)
{
    const int end = qMin(rows_.size(), from + count);
    for (int i = qMax(0, from); i < end; ++i) {
        // ui1: признаки целиком - день, имя, альбом, аватарка.
        const Flags f = flagsAt(rows_, i, group_);
        MessageRow &m = rows_[i];
        if (sameFlags(m, f))
            continue;
        const bool avatar = m.showAvatar != f.avatar;
        const bool album = !sameIds(m.albumIds, f.album);   // ui2: ход альбома - его строк
        applyFlags(&m, f);
        m.version = nextVersion();
        QVector<int> roles;
        roles << Qt::DisplayRole << DayRole << SenderRole << VersionRole;
        if (avatar)
            roles << AvatarRole;
        if (album)
            roles << ProgressRole;
        changed(i, roles);
    }
}

// ===== ui1 =====

void MessageModel::refreshAround(int row)
{
    if (rows_.isEmpty() || row < 0)
        return;
    // От первой строки альбома над row до конца альбома под row + 1: их
    // признаки (сетка первой, «ведомые», аватарка последнего подряд) зависят
    // от соседей с обеих сторон.
    int from = qMin(row, rows_.size() - 1);
    if (from > 0)
        --from;
    while (from > 0 && followerAt(rows_, from))
        --from;
    int to = qMin(row + 1, rows_.size() - 1);
    while (to + 1 < rows_.size() && followerAt(rows_, to + 1))
        ++to;
    refresh(from, to - from + 1);
}

QString MessageModel::leadOf(const QString &id) const
{
    int row = indexOf(id);
    if (row < 0)
        return QString();
    while (row > 0 && rows_.at(row).albumFollower)
        --row;
    return rows_.at(row).id;
}

double MessageModel::maxBubbleWidth(double pageWidth)
{
    return qMax(double(kMinBubble), qMin(pageWidth * 0.8, double(kMaxBubble)));
}

double MessageModel::bubbleWidth(double maxWidth, bool groupOther)
{
    return groupOther ? maxWidth - kAvatarIndent : maxWidth;
}

void MessageModel::touchAlbumLead(int row)
{
    // Строка альбома не первая: перестроить первую (она рисует сетку).
    if (row < 0 || row >= rows_.size() || !rows_.at(row).albumFollower)
        return;
    int lead = row;
    while (lead > 0 && rows_.at(lead).albumFollower)
        --lead;
    rows_[lead].version = nextVersion();
    changed(lead, QVector<int>() << VersionRole);
}

void MessageModel::appendNewer(const QJsonArray &newestFirst)
{
    // От старых к новым, кусками меньше порога моста - в конец: видимое
    // (переход к сообщению держит его наверху экрана) остаётся на месте.
    QVector<MessageRow> newer;
    newer.reserve(newestFirst.size());
    for (int i = newestFirst.size() - 1; i >= 0; --i) {
        MessageRow r = MessageRow::fromJson(newestFirst.at(i).toObject());
        if (indexOf(r.id) >= 0)
            continue;
        newer.append(r);
    }
    if (newer.isEmpty())
        return;
    const int oldCount = rows_.size();
    int at = 0;
    while (at < newer.size()) {
        const int n = qMin(int(kChunkRows), newer.size() - at);
        const int first = rows_.size();
        beginInsertRows(QModelIndex(), first, first + n - 1);
        for (int k = 0; k < n; ++k)
            rows_.append(newer.at(at + k));
        for (int k = first; k < first + n; ++k)
            applyFlags(&rows_[k], flagsAt(rows_, k, group_));
        endInsertRows();
        at += n;
    }
    Q_EMIT countChanged();
    // Последние из прежних (аватарка, альбом) и стыки кусков.
    refresh(qMax(0, oldCount - 1), rows_.size() - qMax(0, oldCount - 1));
}

void MessageModel::setFailed(const QString &id, bool failed)
{
    const int i = indexOf(id);
    if (i < 0 || rows_.at(i).failed == failed)
        return;
    rows_[i].failed = failed;
    changed(i, QVector<int>() << FailedRole);
    touchAlbumLead(i);
}

void MessageModel::setFlash(const QString &id)
{
    for (int i = 0; i < rows_.size(); ++i) {
        const bool lit = !id.isEmpty() && rows_.at(i).id == id;
        if (rows_.at(i).flash == lit)
            continue;
        rows_[i].flash = lit;
        changed(i, QVector<int>() << FlashRole);
    }
}

void MessageModel::setVoicePosition(const QString &id, double pos, const QString &time)
{
    const int i = indexOf(id);
    if (i < 0)
        return;
    MessageRow &m = rows_[i];
    QVector<int> roles;
    if (m.voicePos != pos) {
        m.voicePos = pos;
        roles << VoicePosRole;
    }
    if (m.voiceTime != time) {
        m.voiceTime = time;
        roles << VoiceTimeRole;
    }
    if (!roles.isEmpty())
        changed(i, roles);
}

void MessageModel::setAvatars(AvatarCache *avatars)
{
    if (avatars_)
        disconnect(avatars_, nullptr, this, nullptr);
    avatars_ = avatars;
    if (avatars_)
        connect(avatars_, &AvatarCache::changed, this, &MessageModel::onAvatar);
}

void MessageModel::onAvatar(const QString &jid)
{
    for (int i = 0; i < rows_.size(); ++i) {
        if (rows_.at(i).showAvatar && rows_.at(i).sender == jid)
            changed(i, QVector<int>() << AvatarRole);
    }
}

// ===== /ui1 =====

// ===== ui2: ход передачи вложения =====

void MessageModel::setProgress(const QString &id, qint64 done, qint64 total)
{
    const int i = indexOf(id);
    if (i < 0)
        return;
    // Готово или остановилась - полосы больше нет.
    const bool over = done < 0 || total <= 0 || done >= total;
    const qint64 d = over ? 0 : done;
    const qint64 t = over ? 0 : total;
    MessageRow &m = rows_[i];
    if (m.transferDone == d && m.transferTotal == t)
        return;
    m.transferDone = d;
    m.transferTotal = t;
    progressChanged(i);
}

double MessageModel::progressAt(int row) const
{
    if (row < 0 || row >= rows_.size())
        return -1.0;
    const MessageRow &m = rows_.at(row);
    qint64 done = m.transferDone;
    qint64 total = m.transferTotal;
    // Первая строка альбома рисует всю сетку: ход - всех его строк, что
    // передаются (ведомые - пустые строки высотой 0, их полосы не видно).
    if (m.albumLead()) {
        for (int k = 1; k < m.albumIds.size(); ++k) {
            const MessageRow *r = find(m.albumIds.at(k));
            if (r && r->transferring()) {
                done += r->transferDone;
                total += r->transferTotal;
            }
        }
    }
    if (total <= 0)
        return -1.0;
    return qBound(0.0, double(done) / double(total), 1.0);
}

QStringList MessageModel::transfersOf(const QString &id) const
{
    QStringList out;
    const MessageRow *m = find(id);
    if (!m)
        return out;
    if (m->transferring() || m->busy)
        out << m->id;
    // Альбом: и те его фото, что ещё ждут очереди загрузок (busy без хода) -
    // иначе одно «✕» останавливало бы только идущие, а ждущие шли бы следом.
    if (m->albumLead()) {
        for (int k = 1; k < m->albumIds.size(); ++k) {
            const MessageRow *r = find(m->albumIds.at(k));
            if (r && (r->transferring() || r->busy))
                out << r->id;
        }
    }
    return out;
}

void MessageModel::progressChanged(int row)
{
    changed(row, QVector<int>() << ProgressRole);
    // Ведомая строка альбома: её ход показывает первая.
    if (row < 0 || row >= rows_.size() || !rows_.at(row).albumFollower)
        return;
    int lead = row;
    while (lead > 0 && rows_.at(lead).albumFollower)
        --lead;
    changed(lead, QVector<int>() << ProgressRole);
}

// ===== /ui2 =====

void MessageModel::changed(int row, const QVector<int> &roles)
{
    const QModelIndex at = index(row);
    Q_EMIT dataChanged(at, at, roles);
}

} // namespace wa
