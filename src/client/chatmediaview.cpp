#include "pch_qt.h"
#include "chatmediaview.h"

#include <QtCore/QPointer>

#include "session.h"
#include "log/log.h"
#include "wa/waclient.h"

namespace wa {

ChatMediaView::ChatMediaView(WaSession *session, const QString &chat, QObject *parent)
    : QObject(parent)
    , session_(session)
    , chat_(chat)
    , title_(session->chatTitle(chat).toUpper())
    , media_(new ChatMediaModel(session->client(), chat, QStringLiteral("media"), this))
    , files_(new ChatMediaModel(session->client(), chat, QStringLiteral("files"), this))
    , links_(new ChatMediaModel(session->client(), chat, QStringLiteral("links"), this))
    , audio_(new ChatMediaModel(session->client(), chat, QStringLiteral("audio"), this))
{
}

ChatMediaModel *ChatMediaView::model(int tab) const
{
    switch (tab) {
    case FilesTab: return files_;
    case LinksTab: return links_;
    case AudioTab: return audio_;
    default: return media_;
    }
}

void ChatMediaView::activate(int tab)
{
    model(tab)->load();
}

void ChatMediaView::open(int tab, const QString &id)
{
    ChatMediaModel *m = model(tab);
    const MediaItem *item = m->find(id);
    if (!item)
        return;
    if (tab == LinksTab) {
        const QString url = item->link();
        if (!url.isEmpty())
            Q_EMIT linkRequested(url);
        return;
    }
    if (item->kind == QLatin1String("image")) {
        Q_EMIT photoRequested(id);  // просмотр качает сам и ходит по медиа чата
        return;
    }
    if (item->isVideo()) {
        Q_EMIT videoRequested(id);
        return;
    }
    // Документ, аудио: скачанный - сразу системе, иначе - скачать.
    if (!item->path.isEmpty()) {
        Q_EMIT documentReady(item->path);
        return;
    }
    download(m, id);
}

void ChatMediaView::download(ChatMediaModel *model, const QString &id)
{
    const MediaItem *item = model->find(id);
    if (!item || item->busy)
        return;
    model->setFailed(id, false);
    model->setBusy(id, true);
    QPointer<ChatMediaModel> guard(model);
    ChatMediaView *self = this;
    session_->client()->downloadMedia(chat_, id, this, [self, guard, id](const Reply &r) {
        if (guard)
            guard->setBusy(id, false);
        if (!r.ok || r.text().isEmpty()) {
            if (guard)
                guard->setFailed(id, true);
            Log::fail(QStringLiteral("chat"), QStringLiteral("файл из медиа чата"), r.error);
            Q_EMIT self->failed(QStringLiteral("Документ не открыть"),
                                r.notConnected() ? QStringLiteral("Нет соединения с WhatsApp.") : r.error);
            return;
        }
        if (guard)
            guard->setMediaPath(id, r.text());
        Q_EMIT self->documentReady(r.text());
    });
}

} // namespace wa
