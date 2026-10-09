#include "pch_qt.h"
#include "newchatview.h"

#include "session.h"
#include "wa/waclient.h"

namespace wa {

NewChatView::NewChatView(WaSession *session, QObject *parent)
    : QObject(parent)
    , session_(session)
    , busy_(false)
{
}

void NewChatView::setPhone(const QString &value)
{
    if (value == phone_)
        return;
    phone_ = value;
    Q_EMIT phoneChanged();
}

void NewChatView::open()
{
    if (busy_)
        return;
    QString digits;
    for (int i = 0; i < phone_.size(); ++i) {
        const QChar c = phone_.at(i);
        if (c >= QLatin1Char('0') && c <= QLatin1Char('9'))
            digits += c;
    }
    if (digits.size() < int(kMinDigits)) {
        setResult(QStringLiteral("Номер целиком, с кодом страны."));
        return;
    }

    busy_ = true;
    Q_EMIT canOpenChanged();
    setResult(QStringLiteral("Проверяем номер…"));
    NewChatView *self = this;
    session_->client()->findOnWhatsApp(QLatin1Char('+') + digits, this, [self](const Reply &r) {
        self->busy_ = false;
        Q_EMIT self->canOpenChanged();
        if (!r.ok) {
            self->setResult(QStringLiteral("Не проверить: ") + r.error);
            return;
        }
        const QString jid = r.text();
        if (jid.isEmpty()) {
            self->setResult(QStringLiteral("У этого номера нет WhatsApp."));
            return;
        }
        Q_EMIT self->found(jid);
    });
}

void NewChatView::setResult(const QString &text)
{
    if (text == result_)
        return;
    result_ = text;
    Q_EMIT resultChanged();
}

} // namespace wa
