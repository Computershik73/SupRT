#include "pch_qt.h"
#include "session.h"

#include <QtCore/QDateTime>
#include <QtCore/QUrl>

#include "avatarcache.h"
#include "chatinfoview.h"
#include "chatsession.h"
#include "logview.h"
#include "mediaview.h"
#include "newchatview.h"
#include "newgroupview.h"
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
{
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
    Q_EMIT canRequestCodeChanged();
    if (client_->isRegistered())
        reloadChats();
    else
        setLoginStatus(QStringLiteral("Соединение с WhatsApp…"));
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

void WaSession::setPairingPhone(const QString &value)
{
    if (value == pairingPhone_)
        return;
    pairingPhone_ = value;
    Q_EMIT pairingPhoneChanged();
}

bool WaSession::canRequestCode() const
{
    return client_->isCreated() && !codeBusy_;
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
}

ChatSession *WaSession::openChat(const QString &jid)
{
    // Ребёнок сессии - чтобы не пережить выход, если страница не успела
    // отпустить; обычно его удаляет страница (deleteLater).
    return new ChatSession(this, jid, this);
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
    return new ChatInfoView(this, jid, this);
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
    return new MediaView(client_, chat, id, this);
}

// ----- уведомления о сообщениях -----

void WaSession::setVisible(bool visible)
{
    visible_ = visible;
}

void WaSession::setActiveChat(const QString &jid)
{
    activeChat_ = jid;
}

void WaSession::onMessage(const QString &chat, const QJsonObject &message, bool notify)
{
    // Пока приложение не выгружено, соединение живо, и уведомление -
    // единственный способ узнать о сообщении, не глядя в список. Но не о
    // том чате, что открыт перед глазами.
    if (!notify || message.isEmpty() || chat.isEmpty())
        return;
    if (visible_ && chat == activeChat_)
        return;
    QString body = text::plain(json::str(message, "text"));
    if (body.isEmpty())
        body = text::kindLabel(json::str(message, "kind"));
    const QString sender = json::str(message, "senderName");
    if (chat.endsWith(QLatin1String("@g.us")) && !sender.isEmpty())
        body = sender + QStringLiteral(": ") + body;
    Q_EMIT notifyMessage(chat, chatTitle(chat), body);
}

// ----- команды -----

void WaSession::reconnectNow()
{
    client_->reconnectNow();
}

void WaSession::refresh()
{
    client_->reconnectNow();
    reloadChats();
}

void WaSession::requestCode()
{
    QString digits;
    for (int i = 0; i < pairingPhone_.size(); ++i) {
        const QChar c = pairingPhone_.at(i);
        if (c >= QLatin1Char('0') && c <= QLatin1Char('9'))
            digits += c;
    }
    if (digits.size() < 8) {
        if (!pairingCode_.isEmpty()) {
            pairingCode_.clear();
            Q_EMIT pairingCodeChanged();
        }
        setLoginStatus(QStringLiteral("Номер целиком, с кодом страны."));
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
            self->setLoginStatus(QStringLiteral("Введите этот код на телефоне."));
        } else {
            self->setLoginStatus(QStringLiteral("Код не получить: ") + r.error);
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
        updateUnreadMark();
        WaSession *self = this;
        client_->markRead(jid, this, [self](const Reply &r) {
            if (!r.ok)
                self->report(QStringLiteral("прочитано"), r.error);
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
    // Плашка главной (MainPage.OnState): только то, что требует нажатия.
    if (state == QLatin1String("open")) {
        setBanner(QString());
    } else if (state == QLatin1String("connecting")) {
        // На телефоне - точки в системной строке, как у официального клиента.
        setBanner(phone_ ? QString() : QStringLiteral("соединение…"));
    } else if (state == QLatin1String("waiting")) {
        setBanner(QStringLiteral("нет связи с WhatsApp, повтор… (нажмите, чтобы сейчас)"));
    } else if (state == QLatin1String("closed")) {
        setBanner(closedText(client_->stateReason()) + QStringLiteral(" — нажмите, чтобы подключиться"));
    }

    // Страница входа (LoginPage.OnState).
    if (state == QLatin1String("connecting")) {
        if (qr().isEmpty())
            setLoginStatus(QStringLiteral("Соединение с WhatsApp…"));
    } else if (state == QLatin1String("waiting")) {
        setLoginStatus(QStringLiteral("Нет связи с сервером, повтор…") + errorSuffix());
        setNetworkHint(true);
    } else if (state == QLatin1String("closed")) {
        setLoginStatus(QStringLiteral("Соединение закрыто") + errorSuffix());
    } else if (state == QLatin1String("logged_out")) {
        setLoginStatus(QStringLiteral("Устройство отвязано. Ждём новый код…"));
        Q_EMIT qrChanged();
    } else if (state == QLatin1String("open")) {
        Q_EMIT qrChanged();
    }

    if (state != QLatin1String("open"))
        historyProgress_ = -1;
    updateTray();
    Q_EMIT stateChanged();

    if (state == QLatin1String("open")) {
        // Изменений «с такого-то места» у ядра нет: после (пере)подключения
        // список перечитывается, а неудавшиеся аватарки спрашиваются снова.
        avatars_->retryFailed();
        reloadChats();
        Q_EMIT opened();
    } else if (state == QLatin1String("logged_out")) {
        Q_EMIT loggedOut();
    }
}

void WaSession::onQr(const QString &code)
{
    if (code.isEmpty())
        return;
    setNetworkHint(false);
    setLoginStatus(QStringLiteral("Код обновляется сам, раз в двадцать секунд."));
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
    if (o.isEmpty() || !trimmedSearch().isEmpty())
        return;     // показана выборка поиска, а не весь список
    const ChatRow row = ChatRow::fromJson(o);
    if (row.jid.isEmpty())
        return;
    const bool known = chats_->contains(row.jid) || archived_->contains(row.jid);
    if (!known && row.ts == 0 && !row.group)
        return;     // пустой, без единого сообщения
    // Мог жить в другом списке (разархивировали).
    (row.archived ? chats_ : archived_)->remove(row.jid);
    (row.archived ? archived_ : chats_)->upsert(row);
}

void WaSession::onChatDeleted(const QString &jid)
{
    chats_->remove(jid);
    archived_->remove(jid);
}

void WaSession::onPresence(const QString &chat, const QJsonArray &presences)
{
    const ChatRow *row = findChat(chat);
    if (!row)
        return;
    const bool group = row->group;
    QString typing;
    for (int i = 0; i < presences.size(); ++i) {
        const QJsonObject p = presences.at(i).toObject();
        const QString state = json::str(p, "state");
        const QString who = json::str(p, "jid");
        if (state == QLatin1String("composing"))
            typing = group ? text::Names::get(who) + QStringLiteral(" печатает…") : QStringLiteral("печатает…");
        else if (state == QLatin1String("recording"))
            typing = group ? text::Names::get(who) + QStringLiteral(" записывает…")
                           : QStringLiteral("записывает голосовое…");
    }
    chats_->setTyping(chat, typing);
    archived_->setTyping(chat, typing);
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
