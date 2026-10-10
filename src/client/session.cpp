#include "pch_qt.h"
#include "session.h"

#include <QtCore/QDateTime>
#include <QtCore/QUrl>

#include "avatarcache.h"
#include "chatinfoview.h"
#include "chatmediaview.h"
#include "chatsession.h"
#include "logview.h"
#include "mediaview.h"
#include "messageinfoview.h"
#include "newchatview.h"
#include "newgroupview.h"
#include "profileview.h"
#include "searchview.h"
#include "settingsview.h"
#include "json/jsonread.h"
#include "log/log.h"
#include "settings/settings.h"
#include "text/formats.h"
#include "text/markup.h"
#include "text/names.h"
#include "wa/coreapi.h"
#include "wa/waclient.h"

namespace wa {
namespace {

// Причина закрытия - по-человечески (MainPage.ClosedText в C#).
QString closedText(int reason)
{
    switch (reason) {
    case 440: return QStringLiteral("Сессию открыли на другом устройстве");
    case 405: return QStringLiteral("WhatsApp отклонил версию клиента");
    case 403: return QStringLiteral("Доступ запрещён сервером");
    default: return QStringLiteral("Соединение закрыто (") + QString::number(reason) + QLatin1Char(')');
    }
}

// Почему стёрта сессия (Sup, session/policy.cpp: у каждого кода свой текст) -
// по причине отключения или своему выходу (ядро: error "logout" - WhatsApp
// сказали, "logout-local" - не дозвались, стёрто только здесь).
QString loggedOutReason(int reason)
{
    switch (reason) {
    case 401: return QStringLiteral("Устройство отвязано на телефоне.");
    case 403: return QStringLiteral("WhatsApp отказал этой учётной записи (403) — проверьте номер в WhatsApp на телефоне.");
    case 411:
    case 419: return QStringLiteral("Сессия больше не действительна.");
    default: return QStringLiteral("Устройство отвязано.");
    }
}

// Первая строка статуса входа после отвязки (держится, см. session.h).
QString loggedOutHeadline(int reason, const QString &error)
{
    if (error == QLatin1String("logout"))
        return QStringLiteral("Вы вышли.");
    if (error == QLatin1String("logout-local"))
        return QStringLiteral("Вы вышли, но телефон не ответил: удалите это устройство в «Связанных устройствах» на телефоне.");
    return loggedOutReason(reason);
}

// Пока нового кода нет: причина и «ждём».
QString loggedOutWaiting(const QString &headline)
{
    return headline + QStringLiteral(" Ждём новый код…");
}

QString connectingText()
{
    return QStringLiteral("Соединение с WhatsApp…");
}

bool isGroup(const QString &jid)
{
    return jid.endsWith(QLatin1String("@g.us"));
}

// Прокси для журнала - без имени и пароля.
QString proxyForLog(const QString &url)
{
    if (url.isEmpty())
        return QStringLiteral("напрямую");
    QUrl u(url);
    return u.scheme() + QStringLiteral("://") + u.host() + QLatin1Char(':') + QString::number(u.port());
}

} // namespace

WaSession::WaSession(QObject *parent)
    : QObject(parent)
    , phone_(false)
    , settings_(nullptr)
    , client_(new WaClient(this))
    , avatars_(new AvatarCache(client_, this))
    , chats_(new ChatListModel(avatars_, this))
    , archived_(new ChatListModel(avatars_, this))
    , contacts_(new ContactListModel(avatars_, this))
    , trayProgress_(-1.0)
    , historyProgress_(-1)
    , networkHint_(false)
    , codeBusy_(false)
    , tab_(ChatsTab)
    , chatsGeneration_(0)
    , contactsGeneration_(0)
    , chatsLoaded_(false)
    , contactsLoaded_(false)
    , contactsStale_(false)
    , lastChatsHint_(false)
    , lastContactsHint_(false)
    , visible_(true)
    , active_(true)
    , lastForeground_(true)
    , typingTimeoutMs_(kTypingTimeoutMs)
{
    // «печатает…», за которым не пришла «пауза», снимается само.
    typingSweep_.setInterval(kTypingSweepMs);
    connect(&typingSweep_, &QTimer::timeout, this, &WaSession::sweepTyping);
    // Уведомление - когда за сообщением пришло и событие его чата.
    notifyTimer_.setSingleShot(true);
    notifyTimer_.setInterval(kNotifyDelayMs);
    connect(&notifyTimer_, &QTimer::timeout, this, &WaSession::flushNotifications);
    // Причина отвязки на странице входа - пока первый новый код на экране.
    loginReasonHold_.setSingleShot(true);
    loginReasonHold_.setInterval(kLoginReasonMs);
    connect(&loginReasonHold_, &QTimer::timeout, this, &WaSession::dropLoginReason);

    // История приходит пачками по многу чатов - перечитываем список один раз
    // после паузы, а не на каждую пачку.
    historyReload_.setSingleShot(true);
    historyReload_.setInterval(kHistoryReloadMs);
    connect(&historyReload_, &QTimer::timeout, this, &WaSession::reloadChats);

    // Полминуты без кода почти всегда значат, что сервер не отвечает:
    // WhatsApp закрыт на уровне сети. Подсказка - про прокси.
    slowHint_.setSingleShot(true);
    slowHint_.setInterval(kSlowHintMs);
    connect(&slowHint_, &QTimer::timeout, this, [this]() {
        if (qr().isEmpty())
            setNetworkHint(true);
    });

    connect(client_, &WaClient::stateChanged, this, &WaSession::onState);
    connect(client_, &WaClient::qrReceived, this, &WaSession::onQr);
    connect(client_, &WaClient::meChanged, this, &WaSession::onMe);
    connect(client_, &WaClient::chatChanged, this, &WaSession::onChat);
    connect(client_, &WaClient::chatDeleted, this, &WaSession::onChatDeleted);
    connect(client_, &WaClient::presenceChanged, this, &WaSession::onPresence);
    connect(client_, &WaClient::historySynced, this, &WaSession::onHistory);
    connect(client_, &WaClient::avatarChanged, this, &WaSession::onAvatar);
    connect(client_, &WaClient::batchDone, this, &WaSession::onBatch);
    connect(client_, &WaClient::messageReceived, this, &WaSession::onMessage);
    // ui1
    connect(client_, &WaClient::storageChanged, this, &WaSession::onStorage);
    connect(client_, &WaClient::chatMerged, this, [this](const QString &chat, const QString &into) {
        if (!chat.isEmpty() && !into.isEmpty() && chat != into)
            merged_.insert(chat, into);
    });
}

WaSession::~WaSession()
{
    // Сначала ядро (дети удаляются после тела деструктора): его ответы
    // больше никуда не придут.
    delete client_;
    client_ = nullptr;
    delete settings_;
}

void WaSession::setLocalFolder(const QString &path)
{
    localFolder_ = path;
    if (!settings_)
        settings_ = new Settings(path + QStringLiteral("\\settings.ini"));
}

void WaSession::setAppVersion(const QString &version)
{
    appVersion_ = version;
}

void WaSession::setPhone(bool phone)
{
    phone_ = phone;
}

bool WaSession::start()
{
    if (client_->isCreated())
        return true;
    if (!settings_) {
        startError_ = QStringLiteral("no LocalState");
        return false;
    }
    const QString proxy = WaClient::proxyUrl(*settings_);
    WaClient::applyNetwork(proxy, settings_->tlsBackend());
    Log::write(QStringLiteral("net"), QStringLiteral("сеть: ") + proxyForLog(proxy)
               + QStringLiteral(", TLS ") + QString::number(settings_->tlsBackend()));

    const QByteArray options = WaClient::options(phone_ ? QStringLiteral("Windows Phone") : QStringLiteral("Windows"),
                                                 settings_->detailedLog(), settings_->showOnline(),
                                                 settings_->fullHistory());
    if (!client_->start(localFolder_ + QStringLiteral("\\wa"), options)) {
        startError_ = client_->startError();
        Log::fail(QStringLiteral("app"), QStringLiteral("ядро не запустилось"), startError_);
        return false;
    }
    // Впереди ли приложение - ядру сразу: первое же соединение говорит, «в
    // сети» ли мы.
    applyPresence();
    Q_EMIT canRequestCodeChanged();
    if (client_->isRegistered())
        reloadChats();
    else
        setLoginLine(connectingText());
    updateTray();
    return true;
}

bool WaSession::registered() const
{
    return client_->isRegistered();
}

// ----- свойства -----

QString WaSession::state() const
{
    return client_->state();
}

bool WaSession::connected() const
{
    return client_->isOpen();
}

QString WaSession::qr() const
{
    return client_->qr();
}

bool WaSession::qrWaiting() const
{
    return qr().isEmpty() && client_->state() != QLatin1String("closed");
}

void WaSession::setPairingPhone(const QString &value)
{
    if (value == pairingPhone_)
        return;
    pairingPhone_ = value;
    Q_EMIT pairingPhoneChanged();
}

bool WaSession::canRequestCode() const
{
    // Привязанному код не нужен (и ядро не даст: BaileysCPP переписал бы им
    // свой номер). До экрана кода просить можно: ядро дождётся первого QR.
    return client_->isCreated() && !codeBusy_ && !client_->isOpen() && !client_->isRegistered();
}

void WaSession::setSearch(const QString &value)
{
    // Хранится как введено (иначе каретка прыгает при обратной записи);
    // искать - без пробелов по краям, как Trim() в C#.
    if (value == search_)
        return;
    const QString before = trimmedSearch();
    search_ = value;
    Q_EMIT searchChanged();
    if (trimmedSearch() == before)
        return;
    if (tab_ == ContactsTab)
        loadContacts();
    else
        reloadChats();
    updateHints();
}

void WaSession::setTab(int value)
{
    if (value == tab_)
        return;
    tab_ = value;
    Q_EMIT tabChanged();
    if (tab_ == ContactsTab && (!contactsLoaded_ || contactsStale_))
        loadContacts();
}

bool WaSession::chatsHint() const
{
    return chatsLoaded_ && chats_->count() == 0 && trimmedSearch().isEmpty();
}

// ----- ui1: хранилище, поиск по сообщениям, повтор фото -----

void WaSession::onStorage(const QString &error)
{
    QString text;
    if (error == QLatin1String("full"))
        text = QStringLiteral("Память телефона заполнена: новые сообщения сохранятся, когда освободится место");
    else if (error == QLatin1String("corrupt"))
        text = QStringLiteral("Хранилище переписки повреждено: новое не сохраняется. Подробности — в журнале");
    if (text == storageText_)
        return;
    storageText_ = text;
    Q_EMIT storageChanged();
}

QString WaSession::searchMessagesText() const
{
    const QString q = trimmedSearch();
    return q.isEmpty() ? QStringLiteral("искать в сообщениях")
                       : QStringLiteral("найти «") + q + QStringLiteral("» в сообщениях");
}

QStringList WaSession::searchHistory() const
{
    return settings_ ? settings_->searchHistory() : QStringList();
}

void WaSession::rememberSearch(const QString &query)
{
    // Sup SearchModel::remember: сжатый, без повторов, новые первыми, десять.
    const QString q = query.simplified();
    if (q.isEmpty() || !settings_)
        return;
    QStringList history = settings_->searchHistory();
    history.removeAll(q);
    history.prepend(q);
    while (history.size() > int(kSearchHistory))
        history.removeLast();
    settings_->setSearchHistory(history);
    Q_EMIT searchHistoryChanged();
}

void WaSession::clearSearchHistory()
{
    if (!settings_ || settings_->searchHistory().isEmpty())
        return;
    settings_->setSearchHistory(QStringList());
    Q_EMIT searchHistoryChanged();
}

void WaSession::clearPhotoFailed(const QString &chat, const QString &id)
{
    photosFailed_.remove(chat + QLatin1Char('\n') + id);
}

MessageInfoView *WaSession::createMessageInfoView(const QString &chat, const QString &id)
{
    return new MessageInfoView(this, chatFor(chat), id, this);
}

SearchView *WaSession::createSearchView(const QString &query)
{
    return new SearchView(this, query, this);
}

ChatMediaView *WaSession::createChatMediaView(const QString &chat)
{
    return new ChatMediaView(this, chatFor(chat), this);
}

ProfileView *WaSession::createProfileView()
{
    return new ProfileView(this, this);
}

bool WaSession::contactsHint() const
{
    return contactsLoaded_ && contacts_->count() == 0 && trimmedSearch().isEmpty();
}

QString WaSession::coreVersion() const
{
    const QString v = wa::coreVersion();
    return v.isEmpty() ? QStringLiteral("WaCore.dll не загрузилась") : v;
}

QString WaSession::versionText() const
{
    const QStringList parts = appVersion_.split(QLatin1Char('.'));
    return QStringLiteral("версия ") + QStringList(parts.mid(0, 3)).join(QLatin1Char('.'));
}

// ----- для страниц -----

const ChatRow *WaSession::findChat(const QString &jid) const
{
    if (const ChatRow *r = chats_->find(jid))
        return r;
    return archived_->find(jid);
}

const ChatRow *WaSession::knownChat(const QString &jid) const
{
    QHash<QString, ChatRow>::const_iterator it = known_.constFind(jid);
    if (it != known_.constEnd())
        return &it.value();
    return findChat(jid);
}

QString WaSession::chatTitle(const QString &jid) const
{
    const ChatRow *r = findChat(jid);
    if (r && !r->title.isEmpty())
        return r->title;
    return text::Names::get(jid);
}

bool WaSession::chatPinned(const QString &jid) const
{
    const ChatRow *r = findChat(jid);
    return r && r->pinned;
}

bool WaSession::chatArchived(const QString &jid) const
{
    const ChatRow *r = findChat(jid);
    return r && r->archived;
}

bool WaSession::chatUnread(const QString &jid) const
{
    const ChatRow *r = findChat(jid);
    return r && r->unread != 0;
}

bool WaSession::chatMuted(const QString &jid) const
{
    const ChatRow *r = findChat(jid);
    return r && r->muted();
}

void WaSession::loginShown()
{
    slowHint_.start();
    // Коды перестали сменяться (никто не смотрел) - страница входа снова на
    // экране: новые. Привязанную сессию (440) так не будим.
    if (!client_->isRegistered() && client_->state() == QLatin1String("closed"))
        client_->reconnectNow();
}

ChatSession *WaSession::openChat(const QString &jid)
{
    // Ребёнок сессии - чтобы не пережить выход, если страница не успела
    // отпустить; обычно его удаляет страница (deleteLater).
    return new ChatSession(this, chatFor(jid), this);
}

QString WaSession::chatFor(const QString &jid) const
{
    // Цепочка короткая (LID -> номер); предел - на случай петли в данных.
    QString at = jid;
    for (int i = 0; i < 4; ++i) {
        const QHash<QString, QString>::const_iterator it = merged_.constFind(at);
        if (it == merged_.constEnd())
            break;
        at = it.value();
    }
    return at;
}

bool WaSession::photoFailed(const QString &chat, const QString &id) const
{
    return photosFailed_.contains(chat + QLatin1Char('\n') + id);
}

void WaSession::notePhotoFailed(const QString &chat, const QString &id)
{
    photosFailed_.insert(chat + QLatin1Char('\n') + id);
}

void WaSession::showFailure(const QString &title, const QString &text)
{
    Q_EMIT failed(title, text);
}

void WaSession::reloadChats()
{
    if (!client_->isCreated())
        return;
    const int generation = ++chatsGeneration_;
    const QString query = trimmedSearch();
    WaSession *self = this;
    client_->getChats(false, query, this, [self, generation, query](const Reply &r) {
        if (generation != self->chatsGeneration_)
            return;     // уже набрали другое
        if (!r.ok) {
            Log::fail(QStringLiteral("chat"), QStringLiteral("список чатов"), r.error);
            return;
        }
        QVector<ChatRow> rows;
        const QJsonArray list = r.array();
        for (int i = 0; i < list.size(); ++i)
            rows.append(ChatRow::fromJson(list.at(i).toObject()));
        // Прочитанные, пока нас не было (на телефоне): их уведомления - прочь.
        // Строки свежие (и выборки поиска) - для решений.
        for (int i = 0; i < rows.size(); ++i) {
            const ChatRow *old = self->knownChat(rows.at(i).jid);
            self->noteUnread(rows.at(i).jid, old ? old->unread : 0, rows.at(i).unread);
            self->known_.insert(rows.at(i).jid, rows.at(i));
        }
        self->chats_->merge(rows);
        self->chatsLoaded_ = true;
        self->updateUnreadMark();
        self->updateHints();

        self->client_->getChats(true, query, self, [self, generation](const Reply &a) {
            if (generation != self->chatsGeneration_)
                return;
            if (!a.ok) {
                Log::fail(QStringLiteral("chat"), QStringLiteral("архив"), a.error);
                return;
            }
            QVector<ChatRow> archivedRows;
            const QJsonArray archivedList = a.array();
            for (int i = 0; i < archivedList.size(); ++i)
                archivedRows.append(ChatRow::fromJson(archivedList.at(i).toObject()));
            for (int i = 0; i < archivedRows.size(); ++i) {
                const ChatRow *old = self->knownChat(archivedRows.at(i).jid);
                self->noteUnread(archivedRows.at(i).jid, old ? old->unread : 0, archivedRows.at(i).unread);
                self->known_.insert(archivedRows.at(i).jid, archivedRows.at(i));
            }
            self->archived_->merge(archivedRows);
        });
    });
}

// ----- объекты страниц -----

SettingsView *WaSession::createSettingsView()
{
    return new SettingsView(this, this);
}

ChatInfoView *WaSession::createChatInfoView(const QString &jid)
{
    return new ChatInfoView(this, chatFor(jid), this);
}

NewChatView *WaSession::createNewChatView()
{
    return new NewChatView(this, this);
}

NewGroupView *WaSession::createNewGroupView()
{
    return new NewGroupView(this, this);
}

LogView *WaSession::createLogView()
{
    return new LogView(this);
}

MediaView *WaSession::createMediaView(const QString &chat, const QString &id)
{
    return new MediaView(client_, chat.isEmpty() ? chat : chatFor(chat), id, this);
}

// ----- что на экране: уведомления, «в сети», «прочитано» -----

void WaSession::setVisible(bool visible)
{
    setForegroundParts(visible, active_);
}

void WaSession::setActive(bool active)
{
    setForegroundParts(visible_, active);
}

void WaSession::setForegroundParts(bool visible, bool active)
{
    visible_ = visible;
    active_ = active;
    const bool now = foreground();
    if (now == lastForeground_)
        return;
    lastForeground_ = now;
    applyPresence();
    Q_EMIT foregroundChanged(now);
}

void WaSession::applyPresence()
{
    // Sup: «в сети» - только пока приложение впереди (вечно «в сети»
    // связанное устройство глушит уведомления на самом телефоне), и только
    // если человек это разрешил.
    client_->setForeground(foreground(), settings_ && settings_->showOnline());
}

void WaSession::networkUp()
{
    client_->networkUp();
}

void WaSession::setActiveChat(const QString &parameter)
{
    // ui1: «jid\nid» - открыт у сообщения; на экране - сам чат.
    const int split = parameter.indexOf(QLatin1Char('\n'));
    const QString jid = split >= 0 ? parameter.left(split) : parameter;
    activeChat_ = jid.isEmpty() ? jid : chatFor(jid);
}

void WaSession::setTypingTimeout(int ms)
{
    typingTimeoutMs_ = ms;
    typingSweep_.setInterval(qMax(20, qMin(int(kTypingSweepMs), ms / 4)));
}

void WaSession::setNotifyDelay(int ms)
{
    notifyTimer_.setInterval(ms);
}

void WaSession::setLoginReasonHold(int ms)
{
    loginReasonHold_.setInterval(ms);
}

void WaSession::onMessage(const QString &chat, const QJsonObject &message, bool notify)
{
    if (message.isEmpty() || chat.isEmpty())
        return;
    // Написал - значит, уже не печатает (в группе - только он).
    if (!json::flag(message, "fromMe")) {
        const QString who = isGroup(chat) ? json::str(message, "sender") : chat;
        if (!who.isEmpty() && typing_.value(chat).contains(who)) {
            setTyping(chat, who, QString());
            updateTyping(chat);
        }
    }
    // Пока приложение не выгружено, соединение живо, и уведомление -
    // единственный способ узнать о сообщении, не глядя в список. notify -
    // только живое входящее (не своё, не история). Решаем чуть позже: строка
    // чата ещё не знает об этом сообщении (событие чата - следом).
    if (!notify)
        return;
    PendingNotify &p = pendingNotify_[chat];
    if (p.count == 0) {
        // Что было последним до него: своё последнее потом - ответ, только
        // если это уже другое сообщение.
        const ChatRow *before = knownChat(chat);
        p.lastIdBefore = before ? before->lastId : QString();
    }
    p.message = message;
    ++p.count;
    pendingOrder_.removeAll(chat);
    pendingOrder_.append(chat);
    if (!notifyTimer_.isActive())
        notifyTimer_.start();
}

QString WaSession::notificationBody(const QString &chat, const QJsonObject &message) const
{
    const QString kind = json::str(message, "kind");
    QString body;
    if (kind == QLatin1String("system")) {
        // Живыми с notify приходят только пропущенные звонки (BaileysCPP
        // messages_recv): CALL_MISSED_VOICE 40, _VIDEO 41, _GROUP_VOICE 45,
        // _GROUP_VIDEO 46. О прочих служебных строках не говорим.
        const QJsonObject extra = json::obj(message, "extra");
        const int stub = int(json::num(extra, "stub"));
        if (stub != 40 && stub != 41 && stub != 45 && stub != 46)
            return QString();
        return text::system(extra, json::str(message, "sender"));
    }
    if (kind == QLatin1String("deleted"))
        return QString();
    body = text::plain(json::str(message, "text"));
    if (body.isEmpty())
        body = text::kindLabel(kind);
    // Вид, которого приложение не знает (и групповой звонок), - как в списке.
    if (body.isEmpty())
        body = QStringLiteral("Сообщение");
    if (isGroup(chat)) {
        // Как у Sup: без имени - номер.
        QString sender = json::str(message, "senderName");
        if (sender.isEmpty() && !json::str(message, "sender").isEmpty())
            sender = text::Names::get(json::str(message, "sender"));
        if (!sender.isEmpty())
            body = sender + QStringLiteral(": ") + body;
    }
    return body;
}

void WaSession::flushNotifications()
{
    const QStringList order = pendingOrder_;
    const QHash<QString, PendingNotify> pending = pendingNotify_;
    pendingOrder_.clear();
    pendingNotify_.clear();
    for (int i = 0; i < order.size(); ++i) {
        const QString &chat = order.at(i);
        const PendingNotify p = pending.value(chat);
        // Строка чата уже свежая (Sup, notify::collect - после всей пачки):
        // без звука (до срока или навсегда) и в архиве (а разархивирование
        // новым сообщением уже пришло) - молча; чат уже прочитан или после
        // этого сообщения ответили (с телефона) - тоже. Строка - последняя от
        // ядра, а не из списка: во время поиска список замирает.
        const ChatRow *row = knownChat(chat);
        if (row && (row->muted() || row->archived || row->unread == 0))
            continue;
        if (row && row->lastFromMe) {
            // Своё последнее - ответ, если оно новее: другое, чем было до
            // этого сообщения (пропущенный звонок своё прежнее последнее не
            // сменяет). Не знали прежнего - по времени.
            const bool replied = !row->lastId.isEmpty() && !p.lastIdBefore.isEmpty()
                               ? row->lastId != p.lastIdBefore
                               : row->ts > qint64(json::num(p.message, "ts"));
            if (replied)
                continue;
        }
        // Чат перед глазами, пока приложение впереди (Sup: shouldShow).
        if (foreground() && chat == activeChat_)
            continue;
        const QString body = notificationBody(chat, p.message);
        if (body.isEmpty())
            continue;
        // Название - из строки (с именем из WhatsApp, которое ядро уже
        // записало); строки нет (событие чата не пришло) - имя отправителя у
        // сообщения.
        QString title = row ? row->title : QString();
        if (title.isEmpty() && !isGroup(chat))
            title = json::str(p.message, "senderName");
        if (title.isEmpty())
            title = chatTitle(chat);
        const int unread = row ? (row->unread > 0 ? row->unread : 1) : p.count;
        if (unread > 1)
            title += QStringLiteral(" (") + QString::number(unread) + QLatin1Char(')');
        notified_.insert(chat);
        Q_EMIT notifyMessage(chat, title, body);
    }
}

void WaSession::clearNotification(const QString &chat)
{
    if (pendingNotify_.remove(chat) > 0)
        pendingOrder_.removeAll(chat);
    notified_.remove(chat);
    Q_EMIT notificationCleared(chat);
}

void WaSession::noteUnread(const QString &jid, int before, int now)
{
    // Прочитан (здесь, на телефоне, пока нас не было): у чата больше нет
    // того, о чём говорило уведомление. После перезапуска приложения
    // notified_ пуст, но уведомление прошлого запуска ещё висит - поэтому и
    // по переходу «было непрочитанное - стало 0».
    if (now == 0 && (before != 0 || notified_.contains(jid)))
        clearNotification(jid);
}

void WaSession::chatRead(const QString &jid)
{
    if (!jid.isEmpty())
        clearNotification(jid);
}

// ----- «печатает…» в списке -----

void WaSession::setTyping(const QString &chat, const QString &who, const QString &text)
{
    if (text.isEmpty()) {
        QHash<QString, QHash<QString, Typing> >::iterator c = typing_.find(chat);
        if (c == typing_.end())
            return;
        c.value().remove(who);
        if (c.value().isEmpty())
            typing_.erase(c);
        return;
    }
    Typing t;
    t.text = text;
    t.since = QDateTime::currentMSecsSinceEpoch();
    typing_[chat].insert(who, t);
}

void WaSession::updateTyping(const QString &chat)
{
    const QHash<QString, Typing> who = typing_.value(chat);
    QString text;
    if (who.size() == 1)
        text = who.constBegin().value().text;
    else if (who.size() > 1)
        text = QString::number(who.size()) + QStringLiteral(" печатают…");
    chats_->setTyping(chat, text);
    archived_->setTyping(chat, text);
    if (typing_.isEmpty())
        typingSweep_.stop();
    else if (!typingSweep_.isActive())
        typingSweep_.start();
}

void WaSession::sweepTyping()
{
    // «Пауза» не пришла (собеседник потерял сеть, закрыл приложение): через
    // kTypingTimeoutMs «печатает…» гаснет само, как у WhatsApp.
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QStringList changed;
    QHash<QString, QHash<QString, Typing> >::iterator c = typing_.begin();
    while (c != typing_.end()) {
        QHash<QString, Typing>::iterator w = c.value().begin();
        bool any = false;
        while (w != c.value().end()) {
            if (now - w.value().since >= typingTimeoutMs_) {
                w = c.value().erase(w);
                any = true;
            } else {
                ++w;
            }
        }
        if (any)
            changed.append(c.key());
        if (c.value().isEmpty())
            c = typing_.erase(c);
        else
            ++c;
    }
    for (int i = 0; i < changed.size(); ++i)
        updateTyping(changed.at(i));
    if (typing_.isEmpty())
        typingSweep_.stop();
}

void WaSession::clearTyping()
{
    // Подписки на присутствие живут, пока живо соединение: «пауза» после
    // разрыва уже не придёт.
    const QStringList chats = typing_.keys();
    typing_.clear();
    typingSweep_.stop();
    for (int i = 0; i < chats.size(); ++i)
        updateTyping(chats.at(i));
}

// ----- команды -----

void WaSession::reconnectNow()
{
    // На странице входа - нажатие на QR: человек уже смотрит сюда сам.
    dropLoginReason();
    client_->reconnectNow();
}

void WaSession::refresh()
{
    client_->reconnectNow();
    reloadChats();
}

void WaSession::requestCode()
{
    dropLoginReason();      // человек занят входом: причина прочитана
    QString digits;
    for (int i = 0; i < pairingPhone_.size(); ++i) {
        const QChar c = pairingPhone_.at(i);
        if (c >= QLatin1Char('0') && c <= QLatin1Char('9'))
            digits += c;
    }
    if (digits.size() < 7) {
        if (!pairingCode_.isEmpty()) {
            pairingCode_.clear();
            Q_EMIT pairingCodeChanged();
        }
        setLoginLine(QStringLiteral("Номер целиком, с кодом страны."));
        return;
    }
    if (codeBusy_)
        return;
    codeBusy_ = true;
    Q_EMIT canRequestCodeChanged();
    WaSession *self = this;
    client_->requestPairingCode(digits, this, [self](const Reply &r) {
        self->codeBusy_ = false;
        Q_EMIT self->canRequestCodeChanged();
        if (r.ok) {
            const QString code = r.text();
            self->pairingCode_ = code.size() == 8 ? code.left(4) + QLatin1Char('-') + code.mid(4) : code;
            Q_EMIT self->pairingCodeChanged();
            self->setLoginLine(QStringLiteral("Введите этот код на телефоне."));
        } else {
            self->setLoginLine(QStringLiteral("Код не получить: ") + r.error);
        }
    });
}

void WaSession::loadContacts()
{
    if (!client_->isCreated())
        return;
    const int generation = ++contactsGeneration_;
    WaSession *self = this;
    client_->getContacts(trimmedSearch(), this, [self, generation](const Reply &r) {
        if (generation != self->contactsGeneration_)
            return;
        if (!r.ok) {
            Log::fail(QStringLiteral("chat"), QStringLiteral("контакты"), r.error);
            return;
        }
        QVector<ContactRow> rows;
        const QJsonArray list = r.array();
        for (int i = 0; i < list.size(); ++i)
            rows.append(ContactRow::fromJson(list.at(i).toObject()));
        self->contacts_->setRows(rows);
        self->contactsLoaded_ = true;
        self->contactsStale_ = false;
        self->updateHints();
    });
}

void WaSession::closeSearch()
{
    const bool wasSearching = !trimmedSearch().isEmpty();
    if (!search_.isEmpty()) {
        search_.clear();
        Q_EMIT searchChanged();
    }
    if (!wasSearching)
        return;
    reloadChats();
    if (contactsLoaded_ || tab_ == ContactsTab)
        loadContacts();
    updateHints();
}

void WaSession::pin(const QString &jid)
{
    modify(jid, QStringLiteral("pin"), !chatPinned(jid));
}

void WaSession::archive(const QString &jid)
{
    modify(jid, QStringLiteral("archive"), !chatArchived(jid));
}

void WaSession::toggleRead(const QString &jid)
{
    if (chatUnread(jid)) {
        // Сразу, как в C#: отметка пропадает, не дожидаясь ответа телефона.
        chats_->setUnread(jid, 0);
        archived_->setUnread(jid, 0);
        QHash<QString, ChatRow>::iterator k = known_.find(jid);
        if (k != known_.end())
            k.value().unread = 0;
        updateUnreadMark();
        WaSession *self = this;
        client_->markRead(jid, this, [self, jid](const Reply &r) {
            if (!r.ok)
                self->report(QStringLiteral("прочитано"), r.error);
            else
                self->chatRead(jid);
        });
        return;
    }
    modify(jid, QStringLiteral("markUnread"), true);
}

void WaSession::toggleMute(const QString &jid)
{
    const qint64 until = chatMuted(jid) ? 0 : QDateTime::currentMSecsSinceEpoch() + qint64(kMuteHours) * 3600 * 1000;
    modify(jid, QStringLiteral("muteUntilMs"), double(until));
}

void WaSession::deleteChat(const QString &jid)
{
    modify(jid, QStringLiteral("delete"), true);
}

void WaSession::logout()
{
    WaSession *self = this;
    client_->logout(this, [self](const Reply &r) {
        if (!r.ok)
            self->report(QStringLiteral("выход"), r.error);
    });
}

void WaSession::modify(const QString &jid, const QString &key, const QJsonValue &value)
{
    if (jid.isEmpty())
        return;
    QJsonObject request;
    request.insert(QStringLiteral("chat"), jid);
    request.insert(key, value);
    WaSession *self = this;
    client_->modifyChat(request, this, [self, key](const Reply &r) {
        if (!r.ok)
            self->report(key, r.error);
    });
}

void WaSession::report(const QString &what, const QString &error)
{
    Log::fail(QStringLiteral("chat"), what, error);
    Q_EMIT failed(QStringLiteral("Не вышло"), error.isEmpty() ? what : error);
}

// ----- события ядра -----

QString WaSession::errorSuffix() const
{
    const QString error = client_->stateError();
    return error.isEmpty() ? QString() : QStringLiteral("\n(") + error + QLatin1Char(')');
}

void WaSession::onState(const QString &state)
{
    const bool open = state == QLatin1String("open");
    // Код QR и код привязки живут, пока живо их соединение: со старым на
    // телефоне ничего не выйдет (WaClient код уже убрал).
    const bool connectionChanged = state == QLatin1String("connecting") || state == QLatin1String("waiting")
                                || state == QLatin1String("closed") || state == QLatin1String("stopped");
    // «печатает…» после разрыва не погаснет само: «паузы» уже не будет.
    if (!open)
        clearTyping();

    // Плашка главной (MainPage.OnState): только то, что требует нажатия.
    if (open) {
        setBanner(QString());
    } else if (state == QLatin1String("connecting")) {
        // На телефоне - точки в системной строке, как у официального клиента.
        setBanner(phone_ ? QString() : QStringLiteral("соединение…"));
    } else if (state == QLatin1String("waiting")) {
        setBanner(QStringLiteral("нет связи с WhatsApp, повтор… (нажмите, чтобы сейчас)"));
    } else if (state == QLatin1String("closed")) {
        setBanner(closedText(client_->stateReason()) + QStringLiteral(" — нажмите, чтобы подключиться"));
    }

    // Страница входа (LoginPage.OnState). Причина отвязки держится (ядро
    // соединяется снова сразу же): под ней - что сейчас.
    if (state == QLatin1String("connecting")) {
        if (qr().isEmpty()) {
            loginLine_ = connectingText();
            setLoginStatus(loginReason_.isEmpty() ? loginLine_ : loggedOutWaiting(loginReason_));
        }
    } else if (state == QLatin1String("waiting")) {
        setLoginLine(QStringLiteral("Нет связи с сервером, повтор…") + errorSuffix());
        setNetworkHint(true);
    } else if (state == QLatin1String("closed")) {
        // Коды кончились, пока никто не смотрел (ядро ждёт): новые - по нажатию
        // или когда приложение снова впереди.
        if (client_->stateReason() == 408 && !client_->isRegistered())
            setLoginLine(QStringLiteral("Код устарел — нажмите на него, чтобы получить новый."));
        else
            setLoginLine(QStringLiteral("Соединение закрыто") + errorSuffix());
    } else if (state == QLatin1String("logged_out")) {
        // До первого нового кода - «ждём», потом код под причиной (onQr).
        loginReasonHold_.stop();
        loginReason_ = loggedOutHeadline(client_->stateReason(), client_->stateError());
        loginLine_ = connectingText();
        setLoginStatus(loggedOutWaiting(loginReason_));
    } else if (open) {
        // Вошли снова: причина больше не нужна.
        loginReasonHold_.stop();
        loginReason_.clear();
    }
    if (open || connectionChanged || state == QLatin1String("logged_out")) {
        Q_EMIT qrChanged();
        if (!pairingCode_.isEmpty()) {
            pairingCode_.clear();
            Q_EMIT pairingCodeChanged();
        }
    }
    // Код просить можно, только пока не вошли.
    Q_EMIT canRequestCodeChanged();

    if (!open)
        historyProgress_ = -1;
    updateTray();
    Q_EMIT stateChanged();

    if (open) {
        // Изменений «с такого-то места» у ядра нет: после (пере)подключения
        // список перечитывается, а неудавшиеся аватарки спрашиваются снова.
        avatars_->retryFailed();
        reloadChats();
        Q_EMIT opened();
    } else if (state == QLatin1String("logged_out")) {
        onLoggedOut();
        Q_EMIT loggedOut();
    }
}

void WaSession::onLoggedOut()
{
    // Отвязанной учётной записи больше нет: её списки, отметка «ждут ответа»,
    // «печатает…», память о неудачных фото и уведомления уходят сразу (ядро
    // своё уже стёрло), а не когда войдут снова - может быть, другим номером.
    notifyTimer_.stop();
    pendingNotify_.clear();
    pendingOrder_.clear();
    notified_.clear();
    known_.clear();
    merged_.clear();        // ui1: слияния LID - той учётной записи
    Q_EMIT notificationsCleared();
    clearTyping();
    photosFailed_.clear();
    clearSearchHistory();       // ui1: что искали в переписке старой учётной записи
    avatars_->retryFailed();
    if (!search_.isEmpty()) {
        search_.clear();
        Q_EMIT searchChanged();
    }
    reloadChats();
    if (contactsLoaded_)
        loadContacts();
    const QString error = client_->stateError();
    if (error == QLatin1String("logout-local")) {
        // Телефону не сказали: убрать устройство из «Связанных устройств»
        // может только человек.
        Log::write(QStringLiteral("app"), QStringLiteral("выход: телефон не ответил, стёрто только здесь"));
        Q_EMIT failed(QStringLiteral("Вы вышли"),
                      QStringLiteral("Телефон не ответил: удалите это устройство в «Связанных устройствах» на телефоне."));
    } else if (error != QLatin1String("logout")) {
        // Не свой выход: человек вдруг на странице входа - почему, говорим
        // один раз (а страница входа держит это первой строкой статуса, пока
        // первый новый код на экране).
        Q_EMIT failed(QStringLiteral("Нужно войти снова"), loggedOutReason(client_->stateReason()));
    }
}

void WaSession::onQr(const QString &code)
{
    if (code.isEmpty())
        return;
    setNetworkHint(false);
    setLoginLine(QStringLiteral("Код обновляется сам, раз в двадцать секунд."));
    // Первый код после отвязки: причина остаётся над ним ещё kLoginReasonMs.
    if (!loginReason_.isEmpty() && !loginReasonHold_.isActive())
        loginReasonHold_.start();
    Q_EMIT qrChanged();
}

void WaSession::onMe()
{
    const QJsonObject me = client_->me();
    const QString jid = json::str(me, "jid");
    text::Names::setMe(jid, json::str(me, "lid"));
    meName_ = json::str(me, "name");
    mePhone_ = text::phone(jid);
    Q_EMIT meChanged();
}

void WaSession::onChat(const QJsonObject &o)
{
    if (o.isEmpty())
        return;
    const ChatRow row = ChatRow::fromJson(o);
    if (row.jid.isEmpty())
        return;
    // Прочитан здесь или на телефоне - и во время поиска тоже.
    const ChatRow *old = knownChat(row.jid);
    noteUnread(row.jid, old ? old->unread : 0, row.unread);
    // Свежая строка - для решений (уведомления, «прочитан») и во время поиска:
    // строки выборки замирают, чатов вне её в списке нет.
    known_.insert(row.jid, row);
    if (!trimmedSearch().isEmpty())
        return;     // показана выборка поиска, а не весь список
    const bool known = chats_->contains(row.jid) || archived_->contains(row.jid);
    if (!known && row.ts == 0 && !row.group)
        return;     // пустой, без единого сообщения
    // Мог жить в другом списке (разархивировали).
    (row.archived ? chats_ : archived_)->remove(row.jid);
    (row.archived ? archived_ : chats_)->upsert(row);
}

void WaSession::onChatDeleted(const QString &jid)
{
    known_.remove(jid);
    chats_->remove(jid);
    archived_->remove(jid);
}

void WaSession::onPresence(const QString &chat, const QJsonArray &presences)
{
    const ChatRow *row = findChat(chat);
    if (!row)
        return;
    const bool group = row->group;
    // По участнику (Sup, ConversationPage): «пауза» одного в группе не гасит
    // «печатает…» другого.
    for (int i = 0; i < presences.size(); ++i) {
        const QJsonObject p = presences.at(i).toObject();
        const QString state = json::str(p, "state");
        QString who = json::str(p, "jid");
        if (who.isEmpty())
            who = chat;
        if (state == QLatin1String("composing"))
            setTyping(chat, who, group ? text::Names::get(who) + QStringLiteral(" печатает…") : QStringLiteral("печатает…"));
        else if (state == QLatin1String("recording"))
            setTyping(chat, who, group ? text::Names::get(who) + QStringLiteral(" записывает…")
                                       : QStringLiteral("записывает голосовое…"));
        else
            setTyping(chat, who, QString());
    }
    updateTyping(chat);
}

void WaSession::onHistory(const QJsonObject &e)
{
    historyReload_.start();
    contactsStale_ = true;      // с историей приходят и контакты
    historyProgress_ = json::has(e, "progress") ? int(json::num(e, "progress")) : -1;
    if (historyProgress_ >= 100)
        historyProgress_ = -1;
    updateTray();
    // На телефоне ход загрузки - в системной строке.
    if (phone_)
        return;
    if (json::has(e, "progress") && json::num(e, "progress") < 100)
        setBanner(QStringLiteral("загружается история с телефона… ") + json::str(e, "progress") + QLatin1Char('%'));
    else if (client_->isOpen())
        setBanner(QString());
}

void WaSession::onAvatar(const QString &jid)
{
    avatars_->forget(jid);
}

void WaSession::onBatch()
{
    updateUnreadMark();
    updateHints();
}

// ----- состояние для показа -----

void WaSession::updateTray()
{
    // Ui/SystemTray.cs: «соединение…» и история - бегущими точками в
    // системной строке телефона; app/ показывает это только на 8.1.
    const QString s = client_->state();
    QString text;
    double progress = -1.0;
    if (s == QLatin1String("connecting")) {
        text = QStringLiteral("соединение…");
    } else if (s == QLatin1String("waiting")) {
        text = QStringLiteral("нет связи, повтор…");
    } else if (s == QLatin1String("open") && historyProgress_ >= 0) {
        text = QStringLiteral("история с телефона… ") + QString::number(historyProgress_) + QLatin1Char('%');
        progress = historyProgress_ / 100.0;
    }
    if (text == trayText_ && progress == trayProgress_)
        return;
    trayText_ = text;
    trayProgress_ = progress;
    Q_EMIT trayChanged();
}

void WaSession::setBanner(const QString &text)
{
    if (text == banner_)
        return;
    banner_ = text;
    Q_EMIT bannerChanged();
}

void WaSession::setLoginStatus(const QString &text)
{
    if (text == loginStatus_)
        return;
    loginStatus_ = text;
    Q_EMIT loginStatusChanged();
}

void WaSession::setLoginLine(const QString &text)
{
    loginLine_ = text;
    setLoginStatus(loginReason_.isEmpty() ? text : loginReason_ + QLatin1Char('\n') + text);
}

void WaSession::dropLoginReason()
{
    // Первый код пробыл на экране, или человек сам взялся за вход: дальше -
    // только то, что сейчас.
    loginReasonHold_.stop();
    if (loginReason_.isEmpty())
        return;
    loginReason_.clear();
    setLoginStatus(loginLine_);
}

void WaSession::setNetworkHint(bool on)
{
    if (on == networkHint_)
        return;
    networkHint_ = on;
    Q_EMIT networkHintChanged();
}

void WaSession::updateUnreadMark()
{
    // «WHATSAPP ✉ 2» - сколько чатов ждут ответа (архив не в счёт).
    const int n = chats_->unreadUnmuted();
    const QString mark = n > 0 ? QString::number(n) : QString();
    if (mark == unreadMark_)
        return;
    unreadMark_ = mark;
    Q_EMIT unreadMarkChanged();
}

void WaSession::updateHints()
{
    const bool chats = chatsHint();
    const bool contacts = contactsHint();
    if (chats == lastChatsHint_ && contacts == lastContactsHint_)
        return;
    lastChatsHint_ = chats;
    lastContactsHint_ = contacts;
    Q_EMIT hintsChanged();
}

} // namespace wa
