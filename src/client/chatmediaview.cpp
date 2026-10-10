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
    // Голосовое Opus системе не отдать: ни 8.1, ни «десятка» его не играют
    // (Sup отдавал его наружу - MeeGo Ogg играет). Отдаётся WAV ядра, как
    // проигрывателю чата (ChatSession::prepareVoice).
    if (item->isOpus()) {
        download(m, id, true);
        return;
    }
    // Документ, аудио: скачанный - сразу системе, иначе - скачать.
    if (!item->path.isEmpty()) {
        Q_EMIT documentReady(item->path);
        return;
    }
    download(m, id, false);
}

void ChatMediaView::download(ChatMediaModel *model, const QString &id, bool wav)
{
    const MediaItem *item = model->find(id);
    if (!item || item->busy)
        return;
    model->setFailed(id, false);
    model->setBusy(id, true);
    QPointer<ChatMediaModel> guard(model);
    ChatMediaView *self = this;
    const ReplyHandler done = [self, guard, id, wav](const Reply &r) {
        if (guard)
            guard->setBusy(id, false);
        if (!r.ok || r.text().isEmpty()) {
            if (guard)
                guard->setFailed(id, true);
            Log::fail(QStringLiteral("chat"), wav ? QStringLiteral("голосовое из медиа чата")
                                                  : QStringLiteral("файл из медиа чата"), r.error);
            Q_EMIT self->failed(wav ? QStringLiteral("Не воспроизвести") : QStringLiteral("Документ не открыть"),
                                r.notConnected() ? QStringLiteral("Нет соединения с WhatsApp.") : r.error);
            return;
        }
        // WAV - не файл сообщения (тот остаётся Ogg): строку не трогаем.
        if (guard && !wav)
            guard->setMediaPath(id, r.text());
        Q_EMIT self->documentReady(r.text());
    };
    if (wav)
        session_->client()->voiceWav(chat_, id, this, done);
    else
        session_->client()->downloadMedia(chat_, id, this, done);
}

} // namespace wa
