#include "pch_qt.h"
#include "searchview.h"

#include "avatarcache.h"
#include "session.h"
#include "json/jsonread.h"
#include "log/log.h"
#include "text/formats.h"
#include "text/markup.h"
#include "text/names.h"
#include "wa/waclient.h"

namespace wa {
namespace {

// Силуэт на сером квадрате без аватарки (Segoe UI Symbol): группа, человек.
const ushort kGroupGlyph = 0xE125;
const ushort kPersonGlyph = 0xE13D;

} // namespace

// ----- SearchHit -----

SearchHit SearchHit::fromJson(const QJsonObject &o)
{
    SearchHit h;
    h.chat = json::str(o, "chat");
    h.title = json::str(o, "title");
    h.group = json::flag(o, "group");
    h.id = json::str(o, "id");
    h.ts = json::num(o, "ts");
    h.fromMe = json::flag(o, "fromMe");
    h.sender = json::str(o, "sender");
    h.senderName = json::str(o, "senderName");
    h.kind = json::str(o, "kind");
    h.text = json::str(o, "text");
    return h;
}

// ----- SearchModel -----

SearchModel::SearchModel(AvatarCache *avatars, QObject *parent)
    : QAbstractListModel(parent)
    , avatars_(avatars)
{
    if (avatars_)
        connect(avatars_, &AvatarCache::changed, this, &SearchModel::onAvatar);
}

int SearchModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : rows_.size();
}

QVariant SearchModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= rows_.size())
        return QVariant();
    const SearchHit &h = rows_.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
    case TitleRole:
        return h.title.isEmpty() ? text::Names::get(h.chat) : h.title;
    case KeyRole:
        return h.key();
    case TimeRole:
        return text::chatTime(h.ts);
    case TextRole: {
        // Sup: текст одной строкой; кто написал - как в списке чатов.
        const QString body = text::oneLine(text::quotePreview(h.kind, h.text));
        if (h.fromMe)
            return QStringLiteral("Вы: ") + body;
        if (h.group) {
            const QString who = !h.senderName.isEmpty() ? h.senderName : text::Names::get(h.sender);
            return who.isEmpty() ? body : who + QStringLiteral(": ") + body;
        }
        return body;
    }
    case AvatarRole:
        return avatars_ ? avatars_->path(h.chat) : QString();
    case PlaceholderRole:
        return QString(QChar(h.group ? kGroupGlyph : kPersonGlyph));
    default:
        return QVariant();
    }
}

QHash<int, QByteArray> SearchModel::roleNames() const
{
    QHash<int, QByteArray> roles;
    roles.insert(KeyRole, "key");
    roles.insert(TitleRole, "title");
    roles.insert(TimeRole, "time");
    roles.insert(TextRole, "text");
    roles.insert(AvatarRole, "avatar");
    roles.insert(PlaceholderRole, "placeholder");
    return roles;
}

QString SearchModel::keyAt(int row) const
{
    return row >= 0 && row < rows_.size() ? rows_.at(row).key() : QString();
}

void SearchModel::setRows(const QVector<SearchHit> &rows)
{
    // Новый запрос - новый список: честный сброс (прокрутка - с начала).
    const int before = rows_.size();
    beginResetModel();
    rows_ = rows;
    endResetModel();
    if (before != rows_.size())
        Q_EMIT countChanged();
}

void SearchModel::append(const QVector<SearchHit> &rows)
{
    if (rows.isEmpty())
        return;
    int at = 0;
    while (at < rows.size()) {
        const int n = qMin(int(kChunkRows), rows.size() - at);
        beginInsertRows(QModelIndex(), rows_.size(), rows_.size() + n - 1);
        for (int k = 0; k < n; ++k)
            rows_.append(rows.at(at + k));
        endInsertRows();
        at += n;
    }
    Q_EMIT countChanged();
}

void SearchModel::onAvatar(const QString &jid)
{
    for (int i = 0; i < rows_.size(); ++i) {
        if (rows_.at(i).chat != jid)
            continue;
        const QModelIndex at = index(i);
        Q_EMIT dataChanged(at, at, QVector<int>() << AvatarRole);
    }
}

// ----- SearchView -----

SearchView::SearchView(WaSession *session, const QString &query, QObject *parent)
    : QObject(parent)
    , session_(session)
    , results_(new SearchModel(session->avatars(), this))
    , busy_(false)
    , more_(false)
    , loadingMore_(false)
    , generation_(0)
{
    debounce_.setSingleShot(true);
    debounce_.setInterval(kDebounceMs);
    connect(&debounce_, &QTimer::timeout, this, &SearchView::run);
    connect(session_, &WaSession::searchHistoryChanged, this, [this]() {
        Q_EMIT historyChanged();
        updateEmptyText();
    });
    updateEmptyText();
    if (!query.trimmed().isEmpty())
        setQuery(query);
}

QStringList SearchView::history() const
{
    return session_->searchHistory();
}

bool SearchView::historyShown() const
{
    return query_.trimmed().isEmpty() && !history().isEmpty();
}

void SearchView::setDebounce(int ms)
{
    debounce_.setInterval(ms);
}

void SearchView::setQuery(const QString &value)
{
    // Хранится как введено (обратная запись другого значения сдвинула бы
    // каретку); ищется - без пробелов по краям.
    if (value == query_)
        return;
    const bool wasEmpty = query_.trimmed().isEmpty();
    query_ = value;
    Q_EMIT queryChanged();
    if (wasEmpty != query_.trimmed().isEmpty())
        Q_EMIT historyChanged();    // недавние - пока строка пуста
    if (query_.trimmed().isEmpty()) {
        // Искать нечего: найденного нет сразу (Sup).
        debounce_.stop();
        ++generation_;
        asked_.clear();
        more_ = false;
        results_->setRows(QVector<SearchHit>());
        setBusy(false);
        updateEmptyText();
        return;
    }
    if (query_.trimmed() == asked_ && !busy_)
        return;
    setBusy(true);
    updateEmptyText();
    debounce_.start();
}

void SearchView::run()
{
    const QString q = query_.trimmed();
    if (q.isEmpty())
        return;
    const int generation = ++generation_;
    loadingMore_ = false;
    SearchView *self = this;
    session_->client()->searchMessages(q, QString(), 0, QString(), kPage, this, [self, generation, q](const Reply &r) {
        if (generation != self->generation_)
            return;     // набрали ещё: этот ответ уже не нужен
        QVector<SearchHit> hits;
        if (r.ok) {
            const QJsonArray list = r.array();
            for (int i = 0; i < list.size(); ++i)
                hits.append(SearchHit::fromJson(list.at(i).toObject()));
        } else {
            Log::fail(QStringLiteral("chat"), QStringLiteral("поиск по сообщениям"), r.error);
        }
        self->asked_ = q;
        self->more_ = hits.size() >= int(kPage);
        self->results_->setRows(hits);
        self->setBusy(false);
        self->updateEmptyText();
    });
}

void SearchView::loadMore()
{
    if (!more_ || loadingMore_ || busy_ || results_->count() == 0)
        return;
    loadingMore_ = true;
    const SearchHit &last = results_->at(results_->count() - 1);
    const int generation = generation_;
    SearchView *self = this;
    session_->client()->searchMessages(asked_, QString(), last.ts, last.id, kPage, this,
                                       [self, generation](const Reply &r) {
        self->loadingMore_ = false;
        if (generation != self->generation_ || !r.ok)
            return;
        QVector<SearchHit> hits;
        const QJsonArray list = r.array();
        for (int i = 0; i < list.size(); ++i)
            hits.append(SearchHit::fromJson(list.at(i).toObject()));
        self->more_ = hits.size() >= int(kPage);
        self->results_->append(hits);
    });
}

void SearchView::submit()
{
    session_->rememberSearch(query_);
}

void SearchView::clearHistory()
{
    session_->clearSearchHistory();
}

QString SearchView::open(int row)
{
    const QString key = results_->keyAt(row);
    if (!key.isEmpty())
        session_->rememberSearch(asked_.isEmpty() ? query_ : asked_);
    return key;
}

void SearchView::setBusy(bool value)
{
    if (value == busy_)
        return;
    busy_ = value;
    Q_EMIT busyChanged();
}

void SearchView::updateEmptyText()
{
    QString text;
    const QString q = query_.trimmed();
    if (q.isEmpty())
        text = history().isEmpty() ? QStringLiteral("Найдётся слово или начало слова в любом чате.") : QString();
    else if (!busy_ && results_->count() == 0)
        text = QStringLiteral("Ничего не найдено по «") + q + QStringLiteral("».");
    if (text == emptyText_)
        return;
    emptyText_ = text;
    Q_EMIT emptyTextChanged();
}

} // namespace wa
