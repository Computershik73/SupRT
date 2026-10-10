#include "pch_qt.h"
#include "wa/waclient.h"

#include <QtCore/QUrl>

#include "json/jsonread.h"
#include "log/log.h"
#include "settings/settings.h"
#include "wa/coreapi.h"
#include "wa/corecall.h"
#include "wa/eventpump.h"
#include "wa/mediastream.h"

namespace wa {
namespace {

// Сколько ждать остановки потоков при выходе. Дольше незачем: на телефоне
// процесс после выхода всё равно убивает система.
const unsigned long kPumpStopMs = 1500;
const unsigned long kLaneStopMs = 2000;

QString percent(const QString &s)
{
    // Как Uri.EscapeDataString: всё, кроме A-Z a-z 0-9 - . _ ~
    return QString::fromLatin1(QUrl::toPercentEncoding(s));
}

} // namespace

// ----- Reply -----

bool Reply::notConnected() const
{
    return error.contains(QLatin1String("not connected"), Qt::CaseInsensitive);
}

QJsonObject Reply::object() const
{
    return json::parseObject(data);
}

QJsonArray Reply::array() const
{
    return json::parseArray(data);
}

QString Reply::text() const
{
    return QString::fromUtf8(data);
}

// ----- WaClient -----

WaClient::WaClient(QObject *parent)
    : QObject(parent)
    , client_(nullptr)
    , home_(new CallHome)
    , pump_(nullptr)
    , registered_(false)
    , state_(QStringLiteral("stopped"))
    , reason_(0)
{
    // Какой вызов в какой очереди и почему - в waclient.h.
    lanes_[QueryLane] = new CallLane(QStringLiteral("wa-query"), 1);
    lanes_[ActionLane] = new CallLane(QStringLiteral("wa-action"), 2);
    lanes_[UploadLane] = new CallLane(QStringLiteral("wa-upload"), 2);
    lanes_[MediaLane] = new CallLane(QStringLiteral("wa-media"), 2);
    lanes_[PrefetchLane] = new CallLane(QStringLiteral("wa-prefetch"), 2);
    lanes_[AvatarLane] = new CallLane(QStringLiteral("wa-avatar"), 2);
    lanes_[SendLane] = new CallLane(QStringLiteral("wa-send"), 1);
    lanes_[CancelLane] = new CallLane(QStringLiteral("wa-cancel"), 1);
}

WaClient::~WaClient()
{
    // Порядок важен: сначала насос (он ждёт в очереди ядра), потом
    // соединение, потом очереди вызовов, и только потом сам клиент ядра.
    bool pumpStopped = true;
    if (pump_) {
        pump_->requestInterruption();
        pumpStopped = pump_->wait(kPumpStopMs);
    }
    if (client_ && pumpStopped)
        core().wa_client_stop(client_);
    bool lanesStopped = true;
    for (int i = 0; i < LaneCount; ++i) {
        if (!lanes_[i]->stop(kLaneStopMs))
            lanesStopped = false;
    }
    if (client_ && pumpStopped && lanesStopped)
        core().wa_client_destroy(client_);
    client_ = nullptr;
    if (pumpStopped)
        delete pump_;
    if (lanesStopped) {
        for (int i = 0; i < LaneCount; ++i)
            delete lanes_[i];
        delete home_;
    }
    // Иначе поток ещё в вызове ядра: и он, и очередь, и получатель его
    // ответа (home_) остаются до конца процесса - ответ не найдёт guard и
    // ничего не сделает.
}

QString WaClient::proxyUrl(const Settings &settings)
{
    QString host = settings.proxyHost().trimmed();
    if (host.isEmpty() || settings.proxyPort() <= 0)
        return QString();
    const QString type = settings.proxyType();
    const QString scheme = type == QLatin1String("socks5") ? QStringLiteral("socks5h")
                         : type == QLatin1String("https") ? QStringLiteral("https")
                         : QStringLiteral("http");
    QString auth;
    if (!settings.proxyUser().isEmpty()) {
        auth = percent(settings.proxyUser());
        if (!settings.proxyPassword().isEmpty())
            auth += QLatin1Char(':') + percent(settings.proxyPassword());
        auth += QLatin1Char('@');
    }
    if (host.contains(QLatin1Char(':')) && !host.startsWith(QLatin1Char('[')))
        host = QLatin1Char('[') + host + QLatin1Char(']');      // IPv6
    return scheme + QStringLiteral("://") + auth + host + QLatin1Char(':') + QString::number(settings.proxyPort());
}

QByteArray WaClient::options(const QString &device, bool detailedLog, bool markOnline, bool fullHistory)
{
    QJsonArray browser;
    browser.append(device);
    browser.append(QStringLiteral("Edge"));
    QJsonObject o;
    o.insert(QStringLiteral("browser"), browser);
    o.insert(QStringLiteral("logLevel"), detailedLog ? QStringLiteral("debug") : QStringLiteral("info"));
    o.insert(QStringLiteral("markOnline"), markOnline);
    o.insert(QStringLiteral("syncFullHistory"), fullHistory);
    return json::compact(o);
}

QString WaClient::applyNetwork(const QString &proxyUrl, int tlsBackend)
{
    if (!coreLoaded())
        return QString();
    const QByteArray url = proxyUrl.toUtf8();
    core().wa_set_proxy_url(url.constData());
    // Сразу после вызова и на том же потоке: так устроен wa_last_error.
    const QString problem = coreError();
    core().wa_set_tls_backend(tlsBackend);
    return problem;
}

bool WaClient::start(const QString &dataDir, const QByteArray &opts)
{
    if (client_)
        return true;
    if (!coreLoaded()) {
        startError_ = QStringLiteral("WaCore.dll не загружена");
        return false;
    }
    const QByteArray dir = dataDir.toUtf8();
    client_ = core().wa_client_create(dir.constData(), opts.constData());
    if (!client_) {
        startError_ = coreError();
        return false;
    }
    registered_ = core().wa_client_is_registered(client_) != 0;
    Log::write(QStringLiteral("app"), QStringLiteral("ядро: ") + coreVersion() + QStringLiteral(", данные в ") + dataDir);

    for (int i = 0; i < LaneCount; ++i)
        lanes_[i]->start();
    WaClient *self = this;
    pump_ = new EventPump(client_, home_, this, [self](const QVector<QJsonObject> &events) {
        self->deliverBatch(events);
    });
    pump_->start();

    core().wa_client_start(client_);
    return true;
}

// ----- события -----

void WaClient::deliverBatch(const QVector<QJsonObject> &events)
{
    for (int i = 0; i < events.size(); ++i)
        deliver(events.at(i));
    Q_EMIT batchDone();
}

void WaClient::deliver(const QJsonObject &e)
{
    const QString type = json::str(e, "type");
    if (type == QLatin1String("state")) {
        state_ = json::str(e, "state");
        reason_ = int(json::num(e, "reason"));
        error_ = json::str(e, "error");
        Log::write(QStringLiteral("net"), QStringLiteral("соединение: ") + state_
                   + (reason_ != 0 ? QStringLiteral(" (") + QString::number(reason_) + QLatin1Char(')') : QString())
                   + (error_.isEmpty() ? QString() : QLatin1Char(' ') + error_));
        if (state_ == QLatin1String("open")) {
            qr_.clear();
            registered_ = true;
        } else if (state_ == QLatin1String("connecting") || state_ == QLatin1String("waiting")
                   || state_ == QLatin1String("closed") || state_ == QLatin1String("stopped")) {
            // Код живёт, пока живо его соединение: со старым на телефоне
            // ничего не выйдет. Новое соединение пришлёт свой.
            qr_.clear();
        } else if (state_ == QLatin1String("logged_out")) {
            // Ядро уже стёрло сессию; старый код недействителен - ждём новый.
            // Своей учётной записи больше нет: настройки не должны показывать
            // отвязанную как текущую.
            registered_ = false;
            qr_.clear();
            if (!me_.isEmpty()) {
                me_ = QJsonObject();
                Q_EMIT meChanged();
            }
        }
        Q_EMIT stateChanged(state_);
    } else if (type == QLatin1String("qr")) {
        if (qr_.isEmpty())
            Log::write(QStringLiteral("net"), QStringLiteral("получен QR-код для входа"));
        qr_ = json::str(e, "code");
        state_ = QStringLiteral("qr");
        Q_EMIT qrReceived(qr_);
        Q_EMIT stateChanged(state_);
    } else if (type == QLatin1String("paired")) {
        Log::write(QStringLiteral("net"), QStringLiteral("устройство связано"));
        registered_ = true;
        Q_EMIT paired();
    } else if (type == QLatin1String("me")) {
        me_ = json::obj(e, "me");
        Q_EMIT meChanged();
    } else if (type == QLatin1String("chat")) {
        Q_EMIT chatChanged(json::obj(e, "chat"));
    } else if (type == QLatin1String("chat_delete")) {
        // ui1: LID слит в номер - сначала это, потом удаление (получатель
        // слияния не примет удаление за «чат удалили»).
        const QString into = json::str(e, "mergedInto");
        if (!into.isEmpty())
            Q_EMIT chatMerged(json::str(e, "chat"), into);
        Q_EMIT chatDeleted(json::str(e, "chat"));
    } else if (type == QLatin1String("storage")) {
        // ui1: память заполнена / store.db испорчена / снова пишется.
        const QString error = json::str(e, "error");
        Log::write(QStringLiteral("app"), QStringLiteral("хранилище: ")
                   + (error.isEmpty() ? QStringLiteral("снова пишется") : error));
        Q_EMIT storageChanged(error);
    } else if (type == QLatin1String("message")) {
        Q_EMIT messageReceived(json::str(e, "chat"), json::obj(e, "message"), json::flag(e, "notify"));
    } else if (type == QLatin1String("message_update")) {
        Q_EMIT messageUpdated(json::str(e, "chat"), json::obj(e, "message"));
    } else if (type == QLatin1String("message_delete")) {
        Q_EMIT messageDeleted(json::str(e, "chat"), json::str(e, "id"));
    } else if (type == QLatin1String("presence")) {
        Q_EMIT presenceChanged(json::str(e, "chat"), json::arr(e, "presences"));
    } else if (type == QLatin1String("call")) {
        Q_EMIT callReceived(e);
    } else if (type == QLatin1String("avatar")) {
        Q_EMIT avatarChanged(json::str(e, "jid"));
    } else if (type == QLatin1String("history")) {
        Log::write(QStringLiteral("net"), QStringLiteral("история: сообщений ") + json::str(e, "messages")
                   + QStringLiteral(", чатов ") + json::str(e, "chats")
                   + (json::has(e, "progress") ? QStringLiteral(", ") + json::str(e, "progress") + QLatin1Char('%')
                                               : QString()));
        Q_EMIT historySynced(e);
    }
    deliverActions(type, e);
}

// ----- события этапа «действия» -----

void WaClient::deliverActions(const QString &type, const QJsonObject &e)
{
    if (type == QLatin1String("progress")) {
        Q_EMIT transferProgress(json::str(e, "chat"), json::str(e, "id"), json::num(e, "done"), json::num(e, "total"));
    } else if (type == QLatin1String("stickers")) {
        Q_EMIT stickersChanged();
    } else if (type == QLatin1String("presence") && json::has(e, "online")) {
        // В дополнение к presenceChanged: сколько участников группы в сети.
        Q_EMIT groupOnlineChanged(json::str(e, "chat"), int(json::num(e, "online")));
    }
}

// ----- вызовы: общая часть -----

void WaClient::post(LaneId lane, QObject *ctx, const ReplyHandler &done, const AliveFlag &alive, const Job &job,
                    const JobTicket &ticket)
{
    const QPointer<QObject> guard(ctx ? ctx : this);
    CallHome *home = home_;
    if (!client_) {
        Reply r;
        r.error = QStringLiteral("not connected: core client not created");
        if (done)
            home->post(guard, [done, r]() { done(r); });
        return;
    }
    wa_client *client = client_;
    lanes_[lane]->post([client, home, guard, done, alive, job, ticket]() {
        // Поставивший ушёл, пока задание ждало очереди: в ядро не идём, и
        // отвечать некому.
        if (alive && alive->loadAcquire() == 0)
            return;
        // ui2: отозвано, пока ждало (withdrawJob), - тоже; иначе - «начато»,
        // и отозвать его владелец уже не сможет.
        if (ticket && !ticket->testAndSetOrdered(1, 2))
            return;
        const Reply r = job(client);
        if (done)
            home->post(guard, [done, r]() { done(r); });
    });
}

WaClient::Job WaClient::bufferJob(const BufferCall &call)
{
    return [call](wa_client *c) {
        Reply r;
        int len = 0;
        char *buffer = call(c, &len);
        if (buffer) {
            r.ok = true;
            r.data = takeBuffer(buffer, len);
        } else {
            r.error = coreError();
        }
        return r;
    };
}

void WaClient::callBuffer(LaneId lane, QObject *ctx, const ReplyHandler &done, const BufferCall &call)
{
    post(lane, ctx, done, AliveFlag(), bufferJob(call));
}

void WaClient::callInt(LaneId lane, QObject *ctx, const ReplyHandler &done, const IntCall &call)
{
    post(lane, ctx, done, AliveFlag(), [call](wa_client *c) {
        Reply r;
        r.value = call(c);
        r.ok = r.value >= 0;
        if (!r.ok)
            r.error = coreError();
        return r;
    });
}

// ----- вызовы -----

void WaClient::reconnectNow()
{
    // Не в очередь: ядро только ставит отметку под своим коротким замком и
    // будит цикл соединения (Client::reconnectNow), - а в очереди действий
    // это ждало бы, пока выгрузятся вложения. Так же звал его и C#.
    if (client_)
        core().wa_client_reconnect_now(client_);
}

void WaClient::networkUp()
{
    // Как reconnectNow: отметка под коротким замком ядра.
    if (client_)
        core().wa_client_network_up(client_);
}

void WaClient::setForeground(bool foreground, bool showOnline)
{
    // Не в очередь: ядро только запоминает и ставит «в сети» в очередь
    // своего сокета; две очереди действий могли бы переставить «в сети» и
    // «не в сети», пришедшие подряд.
    if (client_)
        core().wa_client_set_foreground(client_, foreground ? 1 : 0, showOnline ? 1 : 0);
}

void WaClient::getChats(bool archived, const QString &search, QObject *ctx, const ReplyHandler &done)
{
    QJsonObject q;
    q.insert(QStringLiteral("archived"), archived);
    q.insert(QStringLiteral("limit"), 500);
    q.insert(QStringLiteral("search"), search);
    const QByteArray query = json::compact(q);
    callBuffer(QueryLane, ctx, done, [query](wa_client *c, int *len) {
        return core().wa_get_chats(c, query.constData(), len);
    });
}

void WaClient::getChat(const QString &jid, QObject *ctx, const ReplyHandler &done)
{
    const QByteArray j = jid.toUtf8();
    callBuffer(QueryLane, ctx, done, [j](wa_client *c, int *len) { return core().wa_get_chat(c, j.constData(), len); });
}

void WaClient::getMessages(const QString &chat, qint64 beforeTs, const QString &beforeId, int limit,
                           QObject *ctx, const ReplyHandler &done)
{
    QJsonObject q;
    q.insert(QStringLiteral("chat"), chat);
    q.insert(QStringLiteral("beforeTs"), double(beforeTs));
    q.insert(QStringLiteral("beforeId"), beforeId);
    q.insert(QStringLiteral("limit"), limit);
    const QByteArray query = json::compact(q);
    callBuffer(QueryLane, ctx, done, [query](wa_client *c, int *len) {
        return core().wa_get_messages(c, query.constData(), len);
    });
}

void WaClient::getMessage(const QString &chat, const QString &id, QObject *ctx, const ReplyHandler &done)
{
    const QByteArray ch = chat.toUtf8();
    const QByteArray i = id.toUtf8();
    callBuffer(QueryLane, ctx, done, [ch, i](wa_client *c, int *len) {
        return core().wa_get_message(c, ch.constData(), i.constData(), len);
    });
}

void WaClient::getContact(const QString &jid, QObject *ctx, const ReplyHandler &done)
{
    const QByteArray j = jid.toUtf8();
    callBuffer(QueryLane, ctx, done, [j](wa_client *c, int *len) { return core().wa_get_contact(c, j.constData(), len); });
}

void WaClient::getContacts(const QString &search, QObject *ctx, const ReplyHandler &done)
{
    const QByteArray s = search.toUtf8();
    callBuffer(QueryLane, ctx, done, [s](wa_client *c, int *len) { return core().wa_get_contacts(c, s.constData(), len); });
}

void WaClient::getGroup(const QString &jid, QObject *ctx, const ReplyHandler &done)
{
    // Состав группы может идти с сервера (устаревший) - это сеть.
    const QByteArray j = jid.toUtf8();
    callBuffer(ActionLane, ctx, done, [j](wa_client *c, int *len) { return core().wa_get_group(c, j.constData(), len); });
}

void WaClient::refreshMe(QObject *ctx, const ReplyHandler &done)
{
    WaClient *self = this;
    const QPointer<QObject> guard(ctx ? ctx : this);
    callBuffer(QueryLane, this, [self, guard, done](const Reply &r) {
        const QJsonObject me = r.object();
        if (r.ok && !me.isEmpty()) {
            self->me_ = me;
            Q_EMIT self->meChanged();
        }
        if (done && guard)
            done(r);
    }, [](wa_client *c, int *len) { return core().wa_get_me(c, len); });
}

void WaClient::findOnWhatsApp(const QString &phone, QObject *ctx, const ReplyHandler &done)
{
    QJsonArray phones;
    phones.append(phone);
    const QByteArray q = json::compact(phones);
    post(ActionLane, ctx, done, AliveFlag(), [q](wa_client *c) {
        Reply r;
        int len = 0;
        char *buffer = core().wa_on_whatsapp(c, q.constData(), &len);
        if (!buffer) {
            r.error = coreError();
            return r;
        }
        r.ok = true;
        const QJsonArray found = json::parseArray(takeBuffer(buffer, len));
        for (int i = 0; i < found.size(); ++i) {
            const QJsonObject o = found.at(i).toObject();
            if (json::flag(o, "exists")) {
                r.data = json::str(o, "jid").toUtf8();
                break;
            }
        }
        return r;
    });
}

void WaClient::requestPairingCode(const QString &phone, QObject *ctx, const ReplyHandler &done)
{
    const QByteArray p = phone.toUtf8();
    callBuffer(ActionLane, ctx, done, [p](wa_client *c, int *len) {
        return core().wa_request_pairing_code(c, p.constData(), len);
    });
}

void WaClient::sendText(const QString &chat, const QString &text, const QString &quotedId,
                        QObject *ctx, const ReplyHandler &done)
{
    QJsonObject q;
    q.insert(QStringLiteral("chat"), chat);
    q.insert(QStringLiteral("text"), text);
    q.insert(QStringLiteral("quotedId"), quotedId);
    const QByteArray request = json::compact(q);
    // Строка «ещё не ушло» - и ответ (очередь отправки: по порядку, без сети).
    callBuffer(SendLane, ctx, done, [request](wa_client *c, int *len) {
        return core().wa_send_text(c, request.constData(), len);
    });
}

void WaClient::sendMedia(const QJsonObject &request, QObject *ctx, const ReplyHandler &done)
{
    // Выгружает ядро само, потом: здесь - только строка «ещё не ушло», в
    // очереди отправки по порядку с текстами.
    const QByteArray r = json::compact(request);
    callBuffer(SendLane, ctx, done, [r](wa_client *c, int *len) { return core().wa_send_media(c, r.constData(), len); });
}

void WaClient::react(const QString &chat, const QString &id, bool fromMe, const QString &sender,
                     const QString &emoji, QObject *ctx, const ReplyHandler &done)
{
    QJsonObject q;
    q.insert(QStringLiteral("chat"), chat);
    q.insert(QStringLiteral("id"), id);
    q.insert(QStringLiteral("fromMe"), fromMe);
    q.insert(QStringLiteral("sender"), sender);
    q.insert(QStringLiteral("emoji"), emoji);
    const QByteArray r = json::compact(q);
    callInt(ActionLane, ctx, done, [r](wa_client *c) { return core().wa_send_reaction(c, r.constData()); });
}

void WaClient::deleteMessage(const QString &chat, const QString &id, bool fromMe, const QString &sender,
                             qint64 ts, bool forEveryone, QObject *ctx, const ReplyHandler &done)
{
    QJsonObject q;
    q.insert(QStringLiteral("chat"), chat);
    q.insert(QStringLiteral("id"), id);
    q.insert(QStringLiteral("fromMe"), fromMe);
    q.insert(QStringLiteral("sender"), sender);
    q.insert(QStringLiteral("ts"), double(ts));
    q.insert(QStringLiteral("forEveryone"), forEveryone);
    const QByteArray r = json::compact(q);
    callInt(ActionLane, ctx, done, [r](wa_client *c) { return core().wa_delete_message(c, r.constData()); });
}

void WaClient::editMessage(const QString &chat, const QString &id, const QString &text,
                           QObject *ctx, const ReplyHandler &done)
{
    QJsonObject q;
    q.insert(QStringLiteral("chat"), chat);
    q.insert(QStringLiteral("id"), id);
    q.insert(QStringLiteral("text"), text);
    const QByteArray r = json::compact(q);
    callInt(ActionLane, ctx, done, [r](wa_client *c) { return core().wa_edit_message(c, r.constData()); });
}

void WaClient::forward(const QString &fromChat, const QStringList &ids, const QString &to,
                       QObject *ctx, const ReplyHandler &done)
{
    QJsonObject q;
    q.insert(QStringLiteral("chat"), fromChat);
    q.insert(QStringLiteral("ids"), QJsonArray::fromStringList(ids));
    q.insert(QStringLiteral("to"), to);
    const QByteArray r = json::compact(q);
    callInt(ActionLane, ctx, done, [r](wa_client *c) { return core().wa_forward_messages(c, r.constData()); });
}

void WaClient::markRead(const QString &chat, QObject *ctx, const ReplyHandler &done)
{
    const QByteArray ch = chat.toUtf8();
    callInt(ActionLane, ctx, done, [ch](wa_client *c) { return core().wa_mark_read(c, ch.constData()); });
}

void WaClient::sendPresence(const QString &chat, const QString &state, QObject *ctx, const ReplyHandler &done)
{
    const QByteArray ch = chat.toUtf8();
    const QByteArray st = state.toUtf8();
    callInt(ActionLane, ctx, done, [ch, st](wa_client *c) {
        return core().wa_send_presence(c, ch.constData(), st.constData());
    });
}

void WaClient::subscribePresence(const QString &jid, QObject *ctx, const ReplyHandler &done)
{
    const QByteArray j = jid.toUtf8();
    callInt(ActionLane, ctx, done, [j](wa_client *c) { return core().wa_subscribe_presence(c, j.constData()); });
}

void WaClient::modifyChat(const QJsonObject &request, QObject *ctx, const ReplyHandler &done)
{
    const QByteArray r = json::compact(request);
    callInt(ActionLane, ctx, done, [r](wa_client *c) { return core().wa_modify_chat(c, r.constData()); });
}

void WaClient::createGroup(const QString &subject, const QStringList &participants,
                           QObject *ctx, const ReplyHandler &done)
{
    QJsonObject q;
    q.insert(QStringLiteral("subject"), subject);
    q.insert(QStringLiteral("participants"), QJsonArray::fromStringList(participants));
    // Создание группы - несколько запросов к серверу подряд: в очередь
    // выгрузок, а не к коротким действиям.
    const QByteArray r = json::compact(q);
    callBuffer(UploadLane, ctx, done, [r](wa_client *c, int *len) { return core().wa_create_group(c, r.constData(), len); });
}

void WaClient::fetchHistory(const QString &chat, QObject *ctx, const ReplyHandler &done)
{
    const QByteArray ch = chat.toUtf8();
    callInt(ActionLane, ctx, done, [ch](wa_client *c) { return core().wa_fetch_history(c, ch.constData()); });
}

void WaClient::encodeVoice(const QString &wavPath, const QString &oggPath, QObject *ctx, const ReplyHandler &done)
{
    const QByteArray wav = wavPath.toUtf8();
    const QByteArray ogg = oggPath.toUtf8();
    callBuffer(MediaLane, ctx, done, [wav, ogg](wa_client *, int *len) {
        return core().wa_voice_encode(wav.constData(), ogg.constData(), len);
    });
}

void WaClient::downloadMedia(const QString &chat, const QString &id, QObject *ctx, const ReplyHandler &done)
{
    const QByteArray ch = chat.toUtf8();
    const QByteArray i = id.toUtf8();
    callBuffer(MediaLane, ctx, done, [ch, i](wa_client *c, int *len) {
        return core().wa_download_media(c, ch.constData(), i.constData(), len);
    });
}

void WaClient::downloadMedia(const QString &chat, const QString &id, const AliveFlag &alive,
                             QObject *ctx, const ReplyHandler &done)
{
    const QByteArray ch = chat.toUtf8();
    const QByteArray i = id.toUtf8();
    post(MediaLane, ctx, done, alive, bufferJob([ch, i](wa_client *c, int *len) {
        return core().wa_download_media(c, ch.constData(), i.constData(), len);
    }));
}

void WaClient::prefetchMedia(const QString &chat, const QString &id, const AliveFlag &alive,
                             QObject *ctx, const ReplyHandler &done, bool mayAskPhone, const JobTicket &ticket)
{
    const QByteArray ch = chat.toUtf8();
    const QByteArray i = id.toUtf8();
    // Само качающееся телефон о повторной выгрузке не просит (Sup): истёкшая
    // ссылка - отказ сразу, без запроса; просит только нажатие (downloadMedia:
    // фото и стикер ленты скачивает нажатие). mayAskPhone - для того, что иначе
    // не скачать; сейчас его никто не передаёт.
    const int flags = mayAskPhone ? 0 : WA_DL_NO_REUPLOAD;
    post(PrefetchLane, ctx, done, alive, bufferJob([ch, i, flags](wa_client *c, int *len) {
        return core().wa_download_media_ex(c, ch.constData(), i.constData(), flags, len);
    }), ticket);
}

void WaClient::voiceWav(const QString &chat, const QString &id, QObject *ctx, const ReplyHandler &done)
{
    const QByteArray ch = chat.toUtf8();
    const QByteArray i = id.toUtf8();
    callBuffer(MediaLane, ctx, done, [ch, i](wa_client *c, int *len) {
        return core().wa_voice_wav(c, ch.constData(), i.constData(), len);
    });
}

void WaClient::profilePicture(const QString &jid, bool full, QObject *ctx, const ReplyHandler &done)
{
    const QByteArray j = jid.toUtf8();
    const int f = full ? 1 : 0;
    callBuffer(AvatarLane, ctx, done, [j, f](wa_client *c, int *len) {
        return core().wa_profile_picture(c, j.constData(), f, len);
    });
}

void WaClient::networkInfo(QObject *ctx, const ReplyHandler &done)
{
    callBuffer(QueryLane, ctx, done, [](wa_client *, int *len) { return core().wa_network_info(len); });
}

void WaClient::logout(QObject *ctx, const ReplyHandler &done)
{
    callInt(ActionLane, ctx, done, [](wa_client *c) { return core().wa_client_logout(c); });
}

void WaClient::openStream(const QString &chat, const QString &id, QObject *ctx, const StreamHandler &done)
{
    const QPointer<QObject> guard(ctx ? ctx : this);
    CallHome *home = home_;
    if (!client_ || !done) {
        if (done) {
            home->post(guard, [done]() {
                done(std::shared_ptr<StreamSource>(), QStringLiteral("not connected: core client not created"));
            });
        }
        return;
    }
    wa_client *client = client_;
    const QByteArray ch = chat.toUtf8();
    const QByteArray i = id.toUtf8();
    lanes_[MediaLane]->post([client, home, guard, done, ch, i]() {
        std::shared_ptr<StreamSource> source;
        QString error;
        wa_stream *stream = core().wa_stream_open(client, ch.constData(), i.constData());
        if (stream) {
            int len = 0;
            char *info = core().wa_stream_info(stream, &len);
            source = streamSourceFrom(stream, takeBuffer(info, len));
        } else {
            error = coreError();
        }
        // Всегда на поток окна: если получателя уже нет, поток надо закрыть
        // (и не на потоке окна).
        home->postAlways([guard, done, source, error]() {
            if (guard)
                done(source, error);
            else
                closeSource(source);
        });
    });
}

// ----- действия (actions): очередь отправки, передачи, профиль, стикеры -----

void WaClient::resend(const QString &chat, const QString &id, QObject *ctx, const ReplyHandler &done)
{
    const QByteArray ch = chat.toUtf8();
    const QByteArray i = id.toUtf8();
    callInt(SendLane, ctx, done, [ch, i](wa_client *c) { return core().wa_resend(c, ch.constData(), i.constData()); });
}

void WaClient::cancelTransfer(const QString &chat, const QString &id, QObject *ctx, const ReplyHandler &done)
{
    const QByteArray ch = chat.toUtf8();
    const QByteArray i = id.toUtf8();
    // Своя очередь (waclient.h): в очереди действий «✕» ждал бы запросов к
    // серверу, а на потоке окна - замка хранилища ядра (не начатая выгрузка
    // отмечается неудачей там).
    callInt(CancelLane, ctx, done, [ch, i](wa_client *c) {
        return core().wa_cancel_transfer(c, ch.constData(), i.constData());
    });
}

void WaClient::sendSticker(const QString &chat, const QString &path, const QString &quotedId,
                           QObject *ctx, const ReplyHandler &done)
{
    QJsonObject q;
    q.insert(QStringLiteral("chat"), chat);
    q.insert(QStringLiteral("path"), path);
    q.insert(QStringLiteral("quotedId"), quotedId);
    const QByteArray r = json::compact(q);
    // Копия файла и строка «ещё не ушло» - быстро; выгружает ядро само.
    // Очередь отправки: по порядку с текстами и вложениями.
    callBuffer(SendLane, ctx, done, [r](wa_client *c, int *len) { return core().wa_send_sticker(c, r.constData(), len); });
}

void WaClient::getStickers(int limit, QObject *ctx, const ReplyHandler &done)
{
    QJsonObject q;
    q.insert(QStringLiteral("limit"), limit);
    const QByteArray query = json::compact(q);
    callBuffer(QueryLane, ctx, done, [query](wa_client *c, int *len) {
        return core().wa_get_stickers(c, query.constData(), len);
    });
}

void WaClient::getAbout(const QString &jid, QObject *ctx, const ReplyHandler &done)
{
    // Запрос к серверу, как у аватарок (Sup: тот же поток профилей).
    const QByteArray j = jid.toUtf8();
    callBuffer(AvatarLane, ctx, done, [j](wa_client *c, int *len) { return core().wa_get_about(c, j.constData(), len); });
}

void WaClient::updateProfile(const QJsonObject &request, QObject *ctx, const ReplyHandler &done)
{
    const QByteArray r = json::compact(request);
    callInt(UploadLane, ctx, done, [r](wa_client *c) { return core().wa_update_profile(c, r.constData()); });
}

void WaClient::cachedProfilePicture(const QString &jid, bool full, QObject *ctx, const ReplyHandler &done)
{
    const QByteArray j = jid.toUtf8();
    const int flags = WA_PIC_CACHED | (full ? WA_PIC_FULL : 0);
    callBuffer(QueryLane, ctx, done, [j, flags](wa_client *c, int *len) {
        return core().wa_profile_picture_ex(c, j.constData(), flags, len);
    });
}

// ===== ui1: поиск, медиа чата, квитанции, окно вокруг сообщения =====
// Всё - чтения хранилища ядра: очередь хранилища, по порядку.

void WaClient::getMessagesAround(const QString &chat, const QString &id, int before, int after,
                                 QObject *ctx, const ReplyHandler &done)
{
    QJsonObject q;
    q.insert(QStringLiteral("chat"), chat);
    q.insert(QStringLiteral("aroundId"), id);
    q.insert(QStringLiteral("before"), before);
    q.insert(QStringLiteral("after"), after);
    const QByteArray query = json::compact(q);
    callBuffer(QueryLane, ctx, done, [query](wa_client *c, int *len) {
        return core().wa_get_messages(c, query.constData(), len);
    });
}

void WaClient::getMessagesAfter(const QString &chat, qint64 afterTs, const QString &afterId, int limit,
                                QObject *ctx, const ReplyHandler &done)
{
    QJsonObject q;
    q.insert(QStringLiteral("chat"), chat);
    q.insert(QStringLiteral("afterTs"), double(afterTs));
    q.insert(QStringLiteral("afterId"), afterId);
    q.insert(QStringLiteral("limit"), limit);
    const QByteArray query = json::compact(q);
    callBuffer(QueryLane, ctx, done, [query](wa_client *c, int *len) {
        return core().wa_get_messages(c, query.constData(), len);
    });
}

void WaClient::searchMessages(const QString &query, const QString &chat, qint64 beforeTs, const QString &beforeId,
                              int limit, QObject *ctx, const ReplyHandler &done)
{
    QJsonObject q;
    q.insert(QStringLiteral("query"), query);
    q.insert(QStringLiteral("chat"), chat);
    q.insert(QStringLiteral("beforeTs"), double(beforeTs));
    q.insert(QStringLiteral("beforeId"), beforeId);
    q.insert(QStringLiteral("limit"), limit);
    const QByteArray request = json::compact(q);
    callBuffer(QueryLane, ctx, done, [request](wa_client *c, int *len) {
        return core().wa_search_messages(c, request.constData(), len);
    });
}

void WaClient::getChatMedia(const QString &chat, const QString &kind, qint64 beforeTs, const QString &beforeId,
                            int limit, QObject *ctx, const ReplyHandler &done)
{
    QJsonObject q;
    q.insert(QStringLiteral("chat"), chat);
    q.insert(QStringLiteral("kind"), kind);
    q.insert(QStringLiteral("beforeTs"), double(beforeTs));
    q.insert(QStringLiteral("beforeId"), beforeId);
    q.insert(QStringLiteral("limit"), limit);
    const QByteArray request = json::compact(q);
    callBuffer(QueryLane, ctx, done, [request](wa_client *c, int *len) {
        return core().wa_get_chat_media(c, request.constData(), len);
    });
}

void WaClient::getReceipts(const QString &chat, const QString &id, QObject *ctx, const ReplyHandler &done)
{
    const QByteArray ch = chat.toUtf8();
    const QByteArray i = id.toUtf8();
    callBuffer(QueryLane, ctx, done, [ch, i](wa_client *c, int *len) {
        return core().wa_get_receipts(c, ch.constData(), i.constData(), len);
    });
}
// ===== /ui1 =====

} // namespace wa
