#include "pch_qt.h"
#include "forwardview.h"

#include "json/jsonread.h"
#include "log/log.h"
#include "text/formats.h"
#include "wa/waclient.h"

namespace wa {

// ----- ForwardChatModel -----

ForwardChatModel::ForwardChatModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int ForwardChatModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : rows_.size();
}

QVariant ForwardChatModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= rows_.size())
        return QVariant();
    const ForwardChatRow &r = rows_.at(index.row());
    switch (role) {
    case Qt::DisplayRole:       // имя строки для экранного диктора и UI Automation
    case TitleRole:
        return r.title;
    case JidRole:
        return r.jid;
    case DetailRole:
        return r.detail;
    default:
        return QVariant();
    }
}

QHash<int, QByteArray> ForwardChatModel::roleNames() const
{
    QHash<int, QByteArray> roles;
    roles.insert(JidRole, "jid");
    roles.insert(TitleRole, "title");
    roles.insert(DetailRole, "detail");
    return roles;
}

QString ForwardChatModel::jidAt(int row) const
{
    return row >= 0 && row < rows_.size() ? rows_.at(row).jid : QString();
}

void ForwardChatModel::setRows(const QVector<ForwardChatRow> &rows)
{
    // Целиком: отбор меняет список почти весь, а прокрутку тут беречь незачем.
    const int before = rows_.size();
    beginResetModel();
    rows_ = rows;
    endResetModel();
    if (before != rows_.size())
        Q_EMIT countChanged();
}

// ----- ForwardView -----

ForwardView::ForwardView(WaClient *client, const QString &fromChat, const QStringList &ids, QObject *parent)
    : QObject(parent)
    , client_(client)
    , chats_(new ForwardChatModel(this))
    , fromChat_(fromChat)
    , ids_(ids)
    , busy_(false)
    , generation_(0)
{
}

void ForwardView::setFilter(const QString &value)
{
    // Хранится как введено (иначе каретка прыгает при обратной записи),
    // ищется - без пробелов по краям.
    if (value == filter_)
        return;
    const bool same = value.trimmed() == filter_.trimmed();
    filter_ = value;
    Q_EMIT filterChanged();
    if (!same)
        load();
}

void ForwardView::load()
{
    const int generation = ++generation_;
    ForwardView *self = this;
    client_->getChats(false, filter_.trimmed(), this, [self, generation](const Reply &r) {
        if (generation != self->generation_)
            return;     // уже набрали другое
        if (!r.ok) {
            Log::fail(QStringLiteral("chat"), QStringLiteral("выбор чата"), r.error);
            return;
        }
        QVector<ForwardChatRow> rows;
        const QJsonArray list = r.array();
        for (int i = 0; i < list.size(); ++i) {
            const QJsonObject o = list.at(i).toObject();
            const QString jid = json::str(o, "jid");
            // Каналы и группы «пишут только админы» - туда не переслать.
            if (json::flag(o, "readOnly") || jid.endsWith(QLatin1String("@newsletter")))
                continue;
            ForwardChatRow row;
            row.jid = jid;
            row.title = json::str(o, "title");
            row.detail = json::flag(o, "group") ? QStringLiteral("группа") : text::phone(jid);
            rows.append(row);
        }
        self->chats_->setRows(rows);
    });
}

void ForwardView::forwardTo(int row)
{
    const QString to = chats_->jidAt(row);
    if (to.isEmpty() || busy_)
        return;
    busy_ = true;
    Q_EMIT busyChanged();
    ForwardView *self = this;
    client_->forward(fromChat_, ids_, to, this, [self](const Reply &r) {
        self->busy_ = false;
        Q_EMIT self->busyChanged();
        if (r.ok) {
            Q_EMIT self->done();
            return;
        }
        Log::fail(QStringLiteral("chat"), QStringLiteral("пересылка"), r.error);
        Q_EMIT self->failed(QStringLiteral("Не переслалось"), r.error);
    });
}

} // namespace wa
