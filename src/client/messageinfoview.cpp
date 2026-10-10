#include "pch_qt.h"
#include "messageinfoview.h"

#include <QtCore/QDateTime>
#include <QtCore/QJsonArray>

#include "session.h"
#include "json/jsonread.h"
#include "log/log.h"
#include "text/formats.h"
#include "text/names.h"
#include "wa/waclient.h"

namespace wa {

MessageInfoView::MessageInfoView(WaSession *session, const QString &chat, const QString &id, QObject *parent)
    : QObject(parent)
    , session_(session)
    , chat_(chat)
    , id_(id)
    , readers_(new MemberModel(session->avatars(), this))
    , receivers_(new MemberModel(session->avatars(), this))
    , loaded_(false)
{
    reload_.setSingleShot(true);
    reload_.setInterval(kReloadMs);
    connect(&reload_, &QTimer::timeout, this, &MessageInfoView::loadReceipts);
    // Квитанция участника поднимает статус сообщения - перечитать.
    connect(session_->client(), &WaClient::messageUpdated, this, [this](const QString &c, const QJsonObject &m) {
        if (c == chat_ && json::str(m, "id") == id_ && !reload_.isActive())
            reload_.start();
    });
    loadMessage();
    loadReceipts();
}

QString MessageInfoView::readHeader() const
{
    return QStringLiteral("прочитано (") + QString::number(readers_->count()) + QLatin1Char(')');
}

QString MessageInfoView::deliveredHeader() const
{
    return QStringLiteral("доставлено (") + QString::number(receivers_->count()) + QLatin1Char(')');
}

QString MessageInfoView::receiptTime(qint64 ms)
{
    if (ms <= 0)
        return QString();
    const QDateTime t = QDateTime::fromMSecsSinceEpoch(ms).toLocalTime();
    const QDate today = QDate::currentDate();
    const QString hm = t.toString(QStringLiteral("HH:mm"));
    if (t.date() == today)
        return QStringLiteral("сегодня, ") + hm;
    if (t.date() == today.addDays(-1))
        return QStringLiteral("вчера, ") + hm;
    return t.toString(QStringLiteral("dd.MM.yy")) + QStringLiteral(", ") + hm;
}

void MessageInfoView::loadMessage()
{
    MessageInfoView *self = this;
    session_->client()->getMessage(chat_, id_, this, [self](const Reply &r) {
        const QJsonObject m = r.ok ? r.object() : QJsonObject();
        if (m.isEmpty()) {
            if (!r.ok)
                Log::write(QStringLiteral("chat"), QStringLiteral("сведения о сообщении: ") + r.error);
            return;
        }
        const QString kind = json::str(m, "kind");
        self->preview_ = text::oneLine(text::quotePreview(kind, json::str(m, "text")));
        self->sentText_ = QStringLiteral("отправлено ") + text::stamp(json::num(m, "ts"));
        Q_EMIT self->messageChanged();
    });
}

void MessageInfoView::loadReceipts()
{
    MessageInfoView *self = this;
    session_->client()->getReceipts(chat_, id_, this, [self](const Reply &r) {
        if (!r.ok) {
            Log::write(QStringLiteral("chat"), QStringLiteral("кто прочитал: ") + r.error);
            if (!self->loaded_) {
                self->emptyText_ = QStringLiteral("Не получить: ") + r.error;
                Q_EMIT self->receiptsChanged();
            }
            return;
        }
        self->loaded_ = true;
        // Ядро отдаёт дальше всех продвинувшихся первыми (Sup: status DESC).
        QVector<MemberRow> read;
        QVector<MemberRow> delivered;
        const QJsonArray list = r.array();
        for (int i = 0; i < list.size(); ++i) {
            const QJsonObject o = list.at(i).toObject();
            MemberRow row;
            row.jid = json::str(o, "jid");
            const QString name = json::str(o, "name");
            const QString known = text::Names::get(row.jid);
            // Цифры LID - не номер (как у участников в сведениях о группе).
            const bool bareLid = row.jid.endsWith(QLatin1String("@lid")) && known == text::phone(row.jid);
            row.name = !name.isEmpty() && !text::Names::looksLikeNumber(name, row.jid) ? name
                     : bareLid ? QStringLiteral("участник без номера") : known;
            const int status = int(json::num(o, "status"));
            row.detail = receiptTime(json::num(o, "ts"));
            if (status >= 5)
                row.detail = row.detail.isEmpty() ? QStringLiteral("прослушано")
                                                  : row.detail + QStringLiteral(" · прослушано");
            (status >= 4 ? read : delivered).append(row);
        }
        self->readers_->setRows(read);
        self->receivers_->setRows(delivered);
        self->emptyText_ = read.isEmpty() && delivered.isEmpty()
                         ? QStringLiteral("Пока никто не получил это сообщение.") : QString();
        Q_EMIT self->receiptsChanged();
    });
}

} // namespace wa
