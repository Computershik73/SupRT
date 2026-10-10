#include "pch_qt.h"
#include "chatsession.h"

#include <QtCore/QDateTime>
#include <QtCore/QFile>

#include "avatarcache.h"
#include "json/jsonread.h"
#include "log/log.h"
#include "media/outbox.h"
#include "session.h"
#include "settings/settings.h"
#include "text/emoji.h"
#include "text/formats.h"
#include "text/markup.h"
#include "text/names.h"
#include "wa/waclient.h"

namespace wa {
namespace {

// Силуэт на сером квадрате без аватарки (Segoe UI Symbol): группа, человек.
const ushort kGroupGlyph = 0xE125;
const ushort kPersonGlyph = 0xE13D;

// Смайлы панели (Ui/Emoji.cs): лица, руки, сердца и самое ходовое из
// остального. Все - из Unicode 6–8: их рисует и Segoe UI Emoji Windows Phone
// 8.1 (новее - показались бы квадратиками). Кодами, а не строками: исходник
// остаётся без многобайтовых литералов, второй код - FE0F («цветной вид»).
const uint kEmoji[][2] = {
    // лица
    {0x1F600, 0}, {0x1F603, 0}, {0x1F604, 0}, {0x1F601, 0}, {0x1F606, 0}, {0x1F605, 0},
    {0x1F602, 0}, {0x1F60A, 0}, {0x1F607, 0}, {0x1F609, 0}, {0x1F60C, 0}, {0x1F60D, 0},
    {0x1F618, 0}, {0x1F617, 0}, {0x1F619, 0}, {0x1F61A, 0}, {0x1F60B, 0}, {0x1F61C, 0},
    {0x1F61D, 0}, {0x1F61B, 0}, {0x1F60E, 0}, {0x1F60F, 0}, {0x1F612, 0}, {0x1F61E, 0},
    {0x1F614, 0}, {0x1F61F, 0}, {0x1F615, 0}, {0x1F623, 0}, {0x1F616, 0}, {0x1F62B, 0},
    {0x1F629, 0}, {0x1F622, 0}, {0x1F62D, 0}, {0x1F624, 0}, {0x1F620, 0}, {0x1F621, 0},
    {0x1F633, 0}, {0x1F631, 0}, {0x1F628, 0}, {0x1F630, 0}, {0x1F625, 0}, {0x1F613, 0},
    {0x1F62A, 0}, {0x1F634, 0}, {0x1F62C, 0}, {0x1F610, 0}, {0x1F611, 0}, {0x1F636, 0},
    {0x1F62E, 0}, {0x1F62F, 0}, {0x1F632, 0}, {0x1F635, 0}, {0x1F637, 0}, {0x1F608, 0},
    {0x1F47F, 0}, {0x1F47B, 0}, {0x1F480, 0}, {0x1F4A9, 0}, {0x1F648, 0}, {0x1F649, 0},
    {0x1F64A, 0},
    // руки
    {0x1F44D, 0}, {0x1F44E, 0}, {0x1F44C, 0}, {0x270C, 0xFE0F}, {0x1F44A, 0}, {0x270A, 0},
    {0x270B, 0}, {0x1F44B, 0}, {0x1F44F, 0}, {0x1F64C, 0}, {0x1F64F, 0}, {0x1F4AA, 0},
    {0x1F446, 0}, {0x1F447, 0}, {0x1F448, 0}, {0x1F449, 0}, {0x261D, 0xFE0F},
    // сердца
    {0x2764, 0xFE0F}, {0x1F49B, 0}, {0x1F49A, 0}, {0x1F499, 0}, {0x1F49C, 0}, {0x1F494, 0},
    {0x1F495, 0}, {0x1F496, 0}, {0x1F497, 0}, {0x1F498, 0}, {0x1F49D, 0}, {0x1F48B, 0},
    {0x1F48C, 0},
    // разное
    {0x1F525, 0}, {0x2728, 0}, {0x2B50, 0}, {0x1F31F, 0}, {0x1F4A5, 0}, {0x1F4AF, 0},
    {0x1F389, 0}, {0x1F381, 0}, {0x1F382, 0}, {0x1F388, 0}, {0x1F339, 0}, {0x1F337, 0},
    {0x1F33B, 0}, {0x1F340, 0}, {0x2600, 0xFE0F}, {0x2601, 0xFE0F}, {0x2614, 0}, {0x2744, 0xFE0F},
    {0x1F308, 0}, {0x1F319, 0}, {0x26A1, 0}, {0x2615, 0}, {0x1F37A, 0}, {0x1F377, 0},
    {0x1F355, 0}, {0x1F354, 0}, {0x1F370, 0}, {0x1F36B, 0}, {0x1F34E, 0}, {0x1F349, 0},
    {0x1F697, 0}, {0x2708, 0xFE0F}, {0x1F3E0, 0}, {0x26BD, 0}, {0x1F3B5, 0}, {0x1F4F1, 0},
    {0x1F4BB, 0}, {0x1F4F7, 0}, {0x1F4B0, 0}, {0x1F4DE, 0}, {0x2705, 0}, {0x274C, 0},
    {0x2757, 0}, {0x2753, 0}, {0x1F4A4, 0}, {0x1F436, 0}, {0x1F431, 0}, {0x1F43B, 0},
    {0x1F437, 0}, {0x1F412, 0}
};

// Быстрые реакции меню сообщения (ChatPage.QuickReactions): палец вверх,
// сердце, смех до слёз, удивление, слеза, сложенные ладони.
const uint kQuickReactions[][2] = {
    {0x1F44D, 0}, {0x2764, 0xFE0F}, {0x1F602, 0}, {0x1F62E, 0}, {0x1F622, 0}, {0x1F64F, 0}
};

QStringList fromCodes(const uint (*codes)[2], int count)
{
    QStringList out;
    out.reserve(count);
    for (int i = 0; i < count; ++i)
        out.append(QString::fromUcs4(codes[i], codes[i][1] ? 2 : 1));
    return out;
}

// Расширения, которые уходят фото и видео (ChatPage.SendPickedAsync) - те же,
// что предлагает выбор «фото или видео» (platform/filepicking).
const char *const kImageExtensions[] = { ".jpg", ".jpeg", ".png", ".gif" };
const char *const kVideoExtensions[] = { ".mp4", ".mov", ".3gp", ".avi", ".wmv" };

bool oneOf(const QString &extension, const char *const *list, int count)
{
    for (int i = 0; i < count; ++i) {
        if (extension == QLatin1String(list[i]))
            return true;
    }
    return false;
}

// «1 участник», «3 участника», «12 участников».
QString participantsText(int n)
{
    const int mod10 = n % 10;
    const int mod100 = n % 100;
    const QString word = mod10 == 1 && mod100 != 11 ? QStringLiteral("участник")
                       : mod10 >= 2 && mod10 <= 4 && (mod100 < 12 || mod100 > 14) ? QStringLiteral("участника")
                       : QStringLiteral("участников");
    return QString::number(n) + QLatin1Char(' ') + word;
}

// ui3: чат с человеком - номер или LID (не группа, не канал, не рассылка).
bool personJid(const QString &jid)
{
    return jid.endsWith(QLatin1String("@s.whatsapp.net")) || jid.endsWith(QLatin1String("@lid"));
}

} // namespace

ChatSession::ChatSession(WaSession *session, const QString &jid, QObject *parent)
    : QObject(parent)
    , session_(session)
    , client_(session->client())
    , avatars_(session->avatars())
    , messages_(new MessageModel(this))
    , jid_(jid)
    , group_(jid.endsWith(QLatin1String("@g.us")))
    , lastSeen_(0)
    , participants_(0)
    , readOnly_(false)
    , emptyHint_(false)
    , loadingCount_(0)
    , loadingOlder_(false)
    , jumping_(false)
    , noMoreOlder_(false)
    , askedPhone_(false)
    , olderShown_(false)
    , olderBusy_(false)
    , olderText_(QStringLiteral("загрузка более ранних сообщений с телефона…"))
    , generation_(0)
    , replying_(false)
    , lastComposingMs_(0)
    , closed_(false)
    , alive_(makeAliveFlag())
    , mediaPending_(0)
    , captionsPending_(0)
    , callsPending_(0)
    , released_(false)
    , recordShown_(false)
    , recordActive_(false)
    , recordCancelled_(false)
    , recordTime_(QStringLiteral("0:00"))
    , wasOpen_(false)
    , readPending_(false)
    , hasNewer_(false)
    , loadingNewer_(false)
    , attachments_(new AttachmentModel(this))
    , attachmentSerial_(0)
    , emojiGroup_(0)
    , stickers_(new StickerModel(this))
    , stickerTab_(false)
    , stickersLoaded_(false)
    , stickersGeneration_(0)
    , online_(0)
{
    messages_->setGroup(group_);
    // ui1: аватарки авторов у пузырей группы.
    if (group_)
        messages_->setAvatars(avatars_);
    // ui1: вспышка строки, к которой перешли, - и гаснет.
    flashTimer_.setSingleShot(true);
    flashTimer_.setInterval(kFlashMs);
    connect(&flashTimer_, &QTimer::timeout, this, [this]() { messages_->setFlash(QString()); });
    // ui1: слитый в номер чат LID - тот же разговор под номером. Открыт сам
    // номер - сообщения LID теперь его (событий о них нет): последняя
    // страница перечитывается и сливается с показанной (reloadMerged: как
    // historyReload_ - не сбрасывая чтения выше и идущей загрузки); отставшее
    // окно (между ним и последними дыра) не трогаем.
    connect(client_, &WaClient::chatMerged, this, [this](const QString &chat, const QString &into) {
        if (into.isEmpty() || closed_)
            return;
        if (chat == jid_)
            Q_EMIT reopenAs(into);
        else if (into == jid_ && !hasNewer_)
            reloadMerged();
    });

    // Часы записи голосового - четыре раза в секунду.
    recordClock_.setInterval(kRecordClockMs);
    connect(&recordClock_, &QTimer::timeout, this, [this]() {
        if (recordClockStart_.isValid())
            setRecord(recordShown_, recordActive_, text::duration(recordClockStart_.elapsed() / 1000), recordHint_);
    });
    // Подсказка после случайного касания микрофона - и прочь, если снова не держат.
    recordTip_.setSingleShot(true);
    recordTip_.setInterval(kRecordTipMs);
    connect(&recordTip_, &QTimer::timeout, this, [this]() {
        if (!recordActive_)
            endRecordingUi();
    });

    // «печатает…» гаснет у собеседника сам, но «пауза» гасит сразу.
    pauseTyping_.setSingleShot(true);
    pauseTyping_.setInterval(kPauseTypingMs);
    connect(&pauseTyping_, &QTimer::timeout, this, [this]() {
        presence(QStringLiteral("paused"));
        lastComposingMs_ = 0;
    });

    // История с телефона приходит пачками и событий на каждое сообщение не
    // даёт: после паузы перечитываем последнюю страницу, если человек внизу
    // и ничего не листает.
    historyReload_.setSingleShot(true);
    historyReload_.setInterval(kHistoryReloadMs);
    connect(&historyReload_, &QTimer::timeout, this, [this]() {
        // ui1: отставшее окно (переход к сообщению) не перечитывается - дыра
        // между ним и последними сбросила бы его.
        // Переход к сообщению в пути - тоже нет: перечитывание сменило бы
        // поколение, и окно перехода не пришло бы (нажатие на цитату - впустую).
        if (nearEnd() && !loadingOlder_ && !hasNewer_ && !jumping_)
            loadLatest(true);
    });

    // Прочитанным отмечаем не на каждое пришедшее, а раз в секунду - и только
    // пока чат перед глазами (Sup: страница активна и окно активно).
    markRead_.setSingleShot(true);
    markRead_.setInterval(kMarkReadMs);
    connect(&markRead_, &QTimer::timeout, this, &ChatSession::markReadIfShown);
    connect(session_, &WaSession::foregroundChanged, this, [this](bool foreground) {
        // Вернули окно: пришедшее без нас - прочитано теперь.
        if (foreground && readPending_ && !closed_)
            markRead_.start();
    });

    // «печатает…» без «паузы»: столько же, сколько ждёт WhatsApp.
    typingTimeout_.setSingleShot(true);
    typingTimeout_.setInterval(kTypingTimeoutMs);
    connect(&typingTimeout_, &QTimer::timeout, this, [this]() {
        typingBy_.clear();
        typingOrder_.clear();
        // Sup: у собеседника - снова «в сети» (печатал же только что).
        if (group_)
            presence_ = QString();
        else if (presence_ == QStringLiteral("печатает…") || presence_ == QStringLiteral("записывает голосовое…"))
            presence_ = QStringLiteral("в сети");
        updateSubtitle();
    });

    // Телефон не ответил на просьбу о старых сообщениях (выключен, нет
    // сети): перестаём ждать, следующая прокрутка вверх спросит снова.
    phoneTimeout_.setSingleShot(true);
    phoneTimeout_.setInterval(kPhoneTimeoutMs);
    connect(&phoneTimeout_, &QTimer::timeout, this, [this]() {
        askedPhone_ = false;
        setOlder(true, false, QStringLiteral("телефон не ответил — прокрутите вверх, чтобы спросить снова"));
    });

    connect(client_, &WaClient::messageReceived, this,
            [this](const QString &chat, const QJsonObject &message, bool) { onMessage(chat, message); });
    connect(client_, &WaClient::messageUpdated, this, &ChatSession::onMessageUpdated);
    connect(client_, &WaClient::messageDeleted, this, &ChatSession::onMessageDeleted);
    connect(client_, &WaClient::presenceChanged, this, &ChatSession::onPresence);
    connect(client_, &WaClient::chatChanged, this, &ChatSession::onChat);
    connect(client_, &WaClient::stateChanged, this, [this](const QString &) { onState(); });
    connect(client_, &WaClient::historySynced, this, [this](const QJsonObject &) { onHistory(); });
    connect(avatars_, &AvatarCache::changed, this, &ChatSession::onAvatar);
    // ui2: ход передач вложений, избранные стикеры, «N в сети» группы.
    connect(client_, &WaClient::transferProgress, this, &ChatSession::onProgress);
    connect(client_, &WaClient::stickersChanged, this, [this]() {
        if (stickerTab_ && !closed_)
            loadStickers();
    });
    connect(client_, &WaClient::groupOnlineChanged, this, [this](const QString &chat, int online) {
        if (!group_ || chat != jid_ || online == online_)
            return;
        online_ = qMax(0, online);
        updateSubtitle();
    });

    // Название - сразу из списка чатов (если он его знает), уточнит ядро.
    setTitle(session_->chatTitle(jid_));
    if (const ChatRow *row = session_->findChat(jid_))
        readOnly_ = row->readOnly;
    avatar_ = avatars_->path(jid_);
    updateSubtitle();
}

ChatSession::~ChatSession()
{
    // Без вызовов ядра: при выходе из приложения WaSession удаляет клиента
    // ядра раньше своих детей. Страница зовёт close() сама, до deleteLater.
    closed_ = true;
    alive_->storeRelease(0);
}

void ChatSession::open()
{
    loadHeader();
    loadLatest(false);
    if (group_)
        loadGroup();
    // Без связи подписываться не на чем: подпишемся, когда соединение откроется.
    wasOpen_ = client_->isOpen();
    if (wasOpen_)
        subscribePresence();
}

void ChatSession::subscribePresence()
{
    // И для группы: сервер отвечает текущим состоянием (Sup: watchPresence -
    // для любого чата).
    client_->subscribePresence(jid_, this, [](const Reply &r) {
        if (!r.ok)
            Log::write(QStringLiteral("chat"), QStringLiteral("присутствие: ") + r.error);
    });
}

void ChatSession::clearPresence()
{
    presence_.clear();
    typingBy_.clear();
    typingOrder_.clear();
    typingTimeout_.stop();
    online_ = 0;        // ui2: без связи «в сети» в группе не знаем
}

QString ChatSession::groupTyping() const
{
    if (typingOrder_.isEmpty())
        return QString();
    if (typingOrder_.size() == 1)
        return typingBy_.value(typingOrder_.first());
    return QString::number(typingOrder_.size()) + QStringLiteral(" печатают…");
}

void ChatSession::markReadIfShown()
{
    // ui1: окно отстало (открыли у давнего сообщения) - новые, в том числе
    // непрочитанные, не загружены и не показаны: синие галочки за них были бы
    // ложью. Отметим, когда окно дойдёт до последних (setHasNewer(false)).
    if (hasNewer_)
        return;
    // Окно спрятано или позади других - собеседник увидел бы синие галочки
    // за то, что никто не читал. Отметим, когда приложение вернут.
    if (!session_->foreground()) {
        readPending_ = true;
        return;
    }
    readPending_ = false;
    ChatSession *self = this;
    client_->markRead(jid_, this, [self](const Reply &r) {
        if (!r.ok) {
            Log::write(QStringLiteral("chat"), QStringLiteral("прочитано: ") + r.error);
            return;
        }
        // Прочитано здесь - уведомление этого чата больше не нужно.
        self->session_->chatRead(self->jid_);
    });
}

void ChatSession::setTypingTimeout(int ms)
{
    typingTimeout_.setInterval(ms);
}

void ChatSession::close()
{
    if (closed_)
        return;
    closed_ = true;
    // Фото и стикеры, ещё ждущие очереди загрузок, этому чату больше не нужны.
    alive_->storeRelease(0);
    // События ядра закрытому чату не нужны: он может ещё пожить, доотправляя
    // вложение (release), и не должен ни отмечать прочитанным пришедшее, ни
    // перечитывать переписку. Ответы на начатые вызовы - не сигналы, они придут.
    disconnect(client_, nullptr, this, nullptr);
    disconnect(avatars_, nullptr, this, nullptr);
    disconnect(session_, nullptr, this, nullptr);
    pauseTyping_.stop();
    markRead_.stop();
    typingTimeout_.stop();
    readPending_ = false;
    historyReload_.stop();
    phoneTimeout_.stop();
    flashTimer_.stop();
    // ui1: выбранное, но не отправленное - копии в папке исходящих не нужны.
    dropAttachmentFiles();
    // Запись, если шла, страница выбрасывает сама (микрофон - её).
    recordClock_.stop();
    recordTip_.stop();
    recordClockStart_.invalidate();
    recordActive_ = false;
    // Ушли, не дописав: «печатает…» у собеседника гасим сразу. Ответ не
    // нужен - вызов уйдёт и без живого получателя.
    if (lastComposingMs_ != 0) {
        lastComposingMs_ = 0;
        client_->sendPresence(jid_, QStringLiteral("paused"), nullptr, ReplyHandler());
    }
}

// ----- свойства -----

QString ChatSession::placeholder() const
{
    return QString(QChar(group_ ? kGroupGlyph : kPersonGlyph));
}

QStringList ChatSession::emoji() const
{
    // ui1: смайлы открытой вкладки панели.
    return emojiFor(emojiGroup_);
}

QStringList ChatSession::quickReactions()
{
    return fromCodes(kQuickReactions, int(sizeof(kQuickReactions) / sizeof(kQuickReactions[0])));
}

void ChatSession::setDraft(const QString &value)
{
    // Хранится как введено: обратная запись другого значения сдвинула бы
    // каретку.
    if (value == draft_)
        return;
    draft_ = value;
    Q_EMIT draftChanged();
    updateCanSend();

    // «печатает…» у собеседника: не чаще раза в пять секунд, и «пауза» после.
    if (draft_.isEmpty() || !client_->isOpen() || closed_)
        return;
    pauseTyping_.start();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (lastComposingMs_ != 0 && now - lastComposingMs_ < kPauseTypingMs)
        return;
    lastComposingMs_ = now;
    presence(QStringLiteral("composing"));
}

bool ChatSession::canSend() const
{
    // Пока подпись вложения в пути, текст в строке ввода - она и есть.
    // ui1: выбранные файлы - тоже что отправить, когда все скопированы; при
    // правке «отправить» - это правка (файлы ждут в полосе).
    if (readOnly_ || captionsPending_ != 0)
        return false;
    if (!editingId_.isEmpty())
        return !draft_.trimmed().isEmpty();
    if (!attachments_->isEmpty())
        return attachments_->allReady();
    return !draft_.trimmed().isEmpty();
}

void ChatSession::updateCanSend()
{
    Q_EMIT canSendChanged();
}

// ----- шапка -----

void ChatSession::loadHeader()
{
    ChatSession *self = this;
    client_->getChat(jid_, this, [self](const Reply &r) {
        if (!r.ok) {
            Log::fail(QStringLiteral("chat"), QStringLiteral("сведения о чате"), r.error);
            return;
        }
        const QJsonObject chat = r.object();
        const QString title = json::str(chat, "title");
        self->setTitle(title.isEmpty() ? text::phone(self->jid_) : title);
        self->setReadOnly(json::flag(chat, "readOnly"));
        self->updateSubtitle();
    });
}

void ChatSession::loadGroup()
{
    ChatSession *self = this;
    client_->getGroup(jid_, this, [self](const Reply &r) {
        if (!r.ok) {
            Log::write(QStringLiteral("chat"), QStringLiteral("состав группы не получить: ") + r.error);
            return;
        }
        const QJsonArray members = json::arr(r.object(), "participants");
        self->participants_ = members.size();
        for (int i = 0; i < members.size(); ++i) {
            const QJsonObject p = members.at(i).toObject();
            text::Names::remember(json::str(p, "jid"), json::str(p, "name"));
        }
        self->updateSubtitle();
    });
}

void ChatSession::setTitle(const QString &title)
{
    // Имя в шапке - заглавными, как у официального клиента.
    const QString upper = title.toUpper();
    if (upper == title_)
        return;
    title_ = upper;
    Q_EMIT titleChanged();
}

void ChatSession::setReadOnly(bool value)
{
    if (value == readOnly_)
        return;
    readOnly_ = value;
    Q_EMIT readOnlyChanged();
    updateCanSend();
}

void ChatSession::updateSubtitle()
{
    QString text;
    if (!client_->isOpen())
        text = client_->state() == QLatin1String("connecting") ? QStringLiteral("соединение…")
                                                               : QStringLiteral("нет соединения");
    else if (!presence_.isEmpty())
        text = presence_;
    else if (group_ && online_ > 0)
        // ui2: «12 участников, 3 в сети» (presence группы с online).
        text = (participants_ > 0 ? participantsText(participants_) + QStringLiteral(", ") : QString())
             + QString::number(online_) + QStringLiteral(" в сети");
    else if (group_)
        text = participants_ > 0 ? participantsText(participants_) : QStringLiteral("группа");
    else if (personJid(jid_))
        // ui3 (Sup ConversationPage: «Unavailable, or nothing heard yet»): не
        // в сети или ещё ничего не слышно - «был(а) …», если время известно,
        // иначе «не в сети» (и когда оно скрыто). text::lastSeen(0) - «не в сети».
        text = text::lastSeen(lastSeen_);
    else
        text = text::shownNumber(jid_);     // канал, рассылка - как было (ui1)
    if (text == subtitle_)
        return;
    subtitle_ = text;
    Q_EMIT subtitleChanged();
}

void ChatSession::onAvatar(const QString &jid)
{
    if (jid != jid_)
        return;
    const QString path = avatars_->path(jid_);
    if (path == avatar_)
        return;
    avatar_ = path;
    Q_EMIT avatarChanged();
}

// ----- переписка -----

bool ChatSession::nearEnd() const
{
    return !nearEndProbe_ || nearEndProbe_();
}

void ChatSession::setNearEndProbe(const std::function<bool ()> &probe)
{
    nearEndProbe_ = probe;
}

void ChatSession::scrollToEnd()
{
    if (!messages_->isEmpty())
        Q_EMIT scrollToEndRequested();
}

void ChatSession::loadLatest(bool merge)
{
    const int generation = ++generation_;
    jumping_ = false;       // переход, если был, этим окном отменён
    beginLoading();
    ChatSession *self = this;
    client_->getMessages(jid_, 0, QString(), kPageSize, this, [self, generation, merge](const Reply &r) {
        self->endLoading();
        if (generation != self->generation_)
            return;
        if (!r.ok) {
            Log::fail(QStringLiteral("chat"), QStringLiteral("переписка ") + self->jid_, r.error);
            return;
        }
        // ui1: последняя страница - окно снова у последних.
        self->setHasNewer(false);
        self->applyLatest(r.array(), merge);
        if (!merge)
            self->markRead_.start();
    });
}

bool ChatSession::latestGap(const QJsonArray &page) const
{
    if (messages_->isEmpty())
        return true;
    if (page.size() < int(kPageSize))
        return false;
    const QJsonObject oldest = page.at(page.size() - 1).toObject();
    const MessageRow &last = messages_->at(messages_->count() - 1);
    return json::num(oldest, "ts") > last.ts && messages_->indexOf(json::str(oldest, "id")) < 0;
}

void ChatSession::applyLatest(const QJsonArray &page, bool merge)
{
    // Слить можно, только если между показанным и пришедшим нет дыры:
    // страница целиком новее последнего показанного - значит, между ними
    // могли быть ещё сообщения, и список читается заново.
    const bool gap = latestGap(page);
    if (!merge || gap) {
        messages_->reset(page);
        noMoreOlder_ = page.size() < int(kPageSize);
    } else {
        for (int i = page.size() - 1; i >= 0; --i)
            messages_->upsert(page.at(i).toObject());
    }
    setEmptyHint(messages_->isEmpty());
    scrollToEnd();
}

void ChatSession::reloadMerged()
{
    // Как historyReload_: человек внизу и ничего не листает - перечитать и
    // к последним.
    if (nearEnd() && !loadingOlder_ && !jumping_) {
        loadLatest(true);
        return;
    }
    // Читает выше или старшие в пути: generation_ не трогаем (иначе ответ
    // идущей загрузки старших или перехода к цитате выбросился бы), и вниз не
    // прокручиваем - слитое встаёт на своё место.
    const int generation = generation_;
    beginLoading();
    ChatSession *self = this;
    client_->getMessages(jid_, 0, QString(), kPageSize, this, [self, generation](const Reply &r) {
        self->endLoading();
        if (!r.ok) {
            Log::fail(QStringLiteral("chat"), QStringLiteral("переписка ") + self->jid_, r.error);
            return;
        }
        if (generation != self->generation_ || self->hasNewer_)
            return;     // окно сменилось, пока ждали (переход, перечитано): оно и так из хранилища
        self->mergeLatestInPlace(r.array());
    });
}

void ChatSession::mergeLatestInPlace(const QJsonArray &page)
{
    if (messages_->isEmpty()) {
        applyLatest(page, false);
        return;
    }
    if (latestGap(page)) {
        // Слитого больше страницы, и всё новее показанного: сброс увёл бы
        // список из-под пальца - окно теперь отстало, новее - страницами
        // снизу (loadNewer), как после перехода к сообщению.
        setHasNewer(true);
        return;
    }
    for (int i = page.size() - 1; i >= 0; --i)
        messages_->upsert(page.at(i).toObject());
    setEmptyHint(messages_->isEmpty());
}

void ChatSession::loadOlder()
{
    if (loadingOlder_ || noMoreOlder_ || messages_->isEmpty())
        return;
    loadingOlder_ = true;
    beginLoading();
    const MessageRow &first = messages_->at(0);
    const int generation = generation_;
    ChatSession *self = this;
    client_->getMessages(jid_, first.ts, first.id, kPageSize, this, [self, generation](const Reply &r) {
        self->loadingOlder_ = false;
        self->endLoading();
        if (!r.ok) {
            Log::fail(QStringLiteral("chat"), QStringLiteral("старые сообщения"), r.error);
            return;
        }
        if (generation != self->generation_)
            return;     // список перечитан, пока ждали: это «старше» - уже не того
        const QJsonArray page = r.array();
        self->noMoreOlder_ = page.size() < int(kPageSize);
        // Сверху, от новых к старым: видимое остаётся на месте.
        self->messages_->prependOlder(page);
    });
}

void ChatSession::scrolledNearTop(bool intermediate)
{
    scrolledNearTop(intermediate, true);
}

void ChatSession::askPhone()
{
    // Сохранённое кончилось: просим у телефона полсотни сообщений старше
    // самого старого - как WhatsApp Web. Они придут пачкой истории.
    if (askedPhone_ || !client_->isOpen() || messages_->isEmpty())
        return;
    askedPhone_ = true;
    setOlder(true, true, QStringLiteral("загрузка более ранних сообщений с телефона…"));
    ChatSession *self = this;
    client_->fetchHistory(jid_, this, [self](const Reply &r) {
        if (r.ok && r.value > 0) {
            self->phoneTimeout_.start();
            return;
        }
        if (!r.ok)
            Log::write(QStringLiteral("chat"), QStringLiteral("старые сообщения у телефона: ") + r.error);
        self->askedPhone_ = false;
        self->setOlder(false, false, self->olderText_);
    });
}

void ChatSession::setOlder(bool shown, bool busy, const QString &text)
{
    if (shown == olderShown_ && busy == olderBusy_ && text == olderText_)
        return;
    olderShown_ = shown;
    olderBusy_ = busy;
    olderText_ = text;
    Q_EMIT olderChanged();
}

void ChatSession::setEmptyHint(bool value)
{
    if (value == emptyHint_)
        return;
    emptyHint_ = value;
    Q_EMIT emptyHintChanged();
}

void ChatSession::beginLoading()
{
    if (loadingCount_++ == 0)
        Q_EMIT loadingChanged();
}

void ChatSession::endLoading()
{
    if (loadingCount_ > 0 && --loadingCount_ == 0)
        Q_EMIT loadingChanged();
}

// ----- события ядра -----

void ChatSession::onMessage(const QString &chat, const QJsonObject &message)
{
    if (chat != jid_ || message.isEmpty())
        return;
    if (messages_->indexOf(json::str(message, "id")) >= 0) {
        messages_->upsert(message);
        return;
    }
    const bool atEnd = nearEnd();
    // ui1: окно отстало от последних (переход к старому сообщению): новое -
    // не за последней строкой окна, а после дыры; придёт со страницами снизу.
    if (!hasNewer_) {
        messages_->upsert(message);
        setEmptyHint(false);
    }
    const bool fromMe = json::flag(message, "fromMe");
    if (!fromMe) {
        // Написал - значит, уже не печатает (в группе - только он), а в сети
        // он только что был.
        if (group_) {
            const QString who = json::str(message, "sender");
            if (typingBy_.remove(who) > 0) {
                typingOrder_.removeAll(who);
                presence_ = groupTyping();
            }
        } else if (presence_ == QStringLiteral("печатает…") || presence_ == QStringLiteral("записывает голосовое…")) {
            presence_ = QStringLiteral("в сети");
            typingTimeout_.stop();
        }
        updateSubtitle();
        // ui1: в отставшее окно новое не вставлено - и не прочитано: отметится,
        // когда окно дойдёт до последних.
        if (!hasNewer_)
            markRead_.start();
    }
    if (hasNewer_)
        return;
    if (atEnd || fromMe)
        scrollToEnd();
}

void ChatSession::onMessageUpdated(const QString &chat, const QJsonObject &message)
{
    if (chat == jid_ && !message.isEmpty())
        messages_->update(message);
}

void ChatSession::onMessageDeleted(const QString &chat, const QString &id)
{
    if (chat != jid_)
        return;
    messages_->remove(id);
    if (id == replyToId_ || id == editingId_)
        closeReply();
}

void ChatSession::onPresence(const QString &chat, const QJsonArray &presences)
{
    if (chat != jid_)
        return;
    bool typed = false;     // в этом событии кто-то печатает - срок заново
    for (int i = 0; i < presences.size(); ++i) {
        const QJsonObject p = presences.at(i).toObject();
        const QString state = json::str(p, "state");
        const bool typing = state == QLatin1String("composing") || state == QLatin1String("recording");
        typed = typed || typing;
        if (group_) {
            // По участнику (Sup, ConversationPage): «пауза» или «в сети»
            // другого не гасит того, кто печатает.
            const QString who = json::str(p, "jid");
            typingOrder_.removeAll(who);
            if (typing) {
                typingBy_.insert(who, text::Names::get(who) + (state == QLatin1String("composing")
                                                                   ? QStringLiteral(" печатает…")
                                                                   : QStringLiteral(" записывает голосовое…")));
                typingOrder_.append(who);
            } else {
                typingBy_.remove(who);
            }
            continue;
        }
        // ui3 (Sup onPresence: «if (lastSeen > 0) page.lastSeen = lastSeen»):
        // время помнится, пока чат открыт; присутствие без него (скрыто, «в
        // сети») прежнего не стирает.
        const qint64 lastSeen = json::num(p, "lastSeen");
        if (lastSeen > 0)
            lastSeen_ = lastSeen;
        if (state == QLatin1String("composing")) {
            presence_ = QStringLiteral("печатает…");
        } else if (state == QLatin1String("recording")) {
            presence_ = QStringLiteral("записывает голосовое…");
        } else if (state == QLatin1String("available") || state == QLatin1String("paused")) {
            presence_ = QStringLiteral("в сети");
        } else if (state == QLatin1String("unavailable")) {
            presence_.clear();      // ui3: «был(а) …» или «не в сети» - updateSubtitle
        }
    }
    if (group_)
        presence_ = groupTyping();
    // Каждое «печатает…» заводит срок заново (Sup: typingTimeout.restart());
    // «пауза» может и не прийти. Никто не печатает - срок не нужен.
    bool anyTyping = !typingOrder_.isEmpty();
    if (!group_)
        anyTyping = presence_ == QStringLiteral("печатает…") || presence_ == QStringLiteral("записывает голосовое…");
    if (typed && anyTyping)
        typingTimeout_.start();
    else if (!anyTyping)
        typingTimeout_.stop();
    updateSubtitle();
}

void ChatSession::onChat(const QJsonObject &chat)
{
    if (json::str(chat, "jid") != jid_)
        return;
    const QString title = json::str(chat, "title");
    if (!title.isEmpty())
        setTitle(title);
    setReadOnly(json::flag(chat, "readOnly"));
}

void ChatSession::onState()
{
    const bool open = client_->isOpen();
    if (open && !wasOpen_ && !closed_) {
        // Подписка жила одно соединение (и не вышла, если чат открыли без
        // связи): после каждого (пере)подключения - снова. Состав группы -
        // заодно (ядро отдаст из своего запаса, если он свежий).
        subscribePresence();
        if (group_)
            loadGroup();
    } else if (!open && wasOpen_) {
        // Без связи присутствия нет: старое «в сети» после разрыва не вернётся.
        clearPresence();
    }
    wasOpen_ = open;
    updateSubtitle();
}

void ChatSession::onHistory()
{
    if (askedPhone_) {
        // Телефон прислал то, что просили (или другую пачку - всё равно в
        // хранилище могло появиться старшее): дочитываем вверх.
        askedPhone_ = false;
        phoneTimeout_.stop();
        setOlder(false, false, olderText_);
        noMoreOlder_ = false;
        loadOlder();
        return;
    }
    historyReload_.start();
}

// ----- отправка -----

void ChatSession::send()
{
    if (readOnly_)
        return;
    const QString text = draft_.trimmed();
    // ui1 (Sup ConversationPage): при правке «отправить» - это правка;
    // выбранные файлы остаются в полосе до следующего «отправить».
    if (!editingId_.isEmpty()) {
        sendEdit(editingId_, text);
        return;
    }
    // ui1: выбранные файлы - по порядку, текст - подписью к первому.
    if (!attachments_->isEmpty()) {
        if (canSend())
            sendAttachments(text, replyToId_);
        return;
    }
    if (text.isEmpty())
        return;
    const QString replyTo = replyToId_;
    setDraft(QString());
    closeReply();
    sendTextNow(text, replyTo);
}

void ChatSession::sendTextNow(const QString &text, const QString &replyTo)
{
    // Ответ ядра - строка «ещё не ушло» (сразу: очередь отправки не ждёт
    // сети), строка ввода уже свободна. Страница может уйти раньше ответа:
    // чат дождётся его (release), и неудача не пропадёт молча.
    beginCall();
    ChatSession *self = this;
    client_->sendText(jid_, text, replyTo, this, [self, text, replyTo](const Reply &r) {
        if (!r.ok) {
            // Ядро не взяло - текст не пропадает.
            self->restoreText(text, replyTo);
            self->say(QStringLiteral("Не отправилось"), r);
        } else {
            self->showSent(r.object());
        }
        self->endCall();
    });
}

void ChatSession::sendEdit(const QString &idRef, const QString &text)
{
    // Копия: send() передаёт сюда editingId_, а его чистит closeReply() ниже.
    const QString id = idRef;
    if (text.isEmpty())
        return;
    // ui1: правка без изменений не уходит (Sup: edited !== editText) - у
    // собеседника иначе появилось бы «изм.» на том же тексте.
    const MessageRow *original = messages_->find(id);
    if (original && original->text.trimmed() == text) {
        closeReply();
        return;
    }
    closeReply();       // и строку ввода (правка в ней)
    beginCall();
    ChatSession *self = this;
    // Правка уходит на сервер в самом вызове: строка ввода её не ждёт.
    client_->editMessage(jid_, id, text, this, [self, id, text](const Reply &r) {
        if (!r.ok) {
            self->restoreEdit(id, text);
            self->say(QStringLiteral("Не отправилось"), r);
        }
        self->endCall();
    });
}

void ChatSession::restoreText(const QString &text, const QString &replyTo)
{
    // Строку ввода уже заняли новым (она свободна сразу после «отправить») -
    // не затираем: неудача сказана диалогом.
    if (closed_ || !draft_.isEmpty() || replying_)
        return;
    if (!replyTo.isEmpty())
        startReply(replyTo);
    setDraft(text);
}

void ChatSession::restoreEdit(const QString &id, const QString &text)
{
    if (closed_ || !draft_.isEmpty() || replying_)
        return;
    // Снова правкой того же сообщения, а не новым текстом.
    const MessageRow *m = messages_->find(id);
    editingId_ = id;
    replyToId_.clear();
    replyTitle_ = QStringLiteral("Изменение сообщения");
    replyText_ = m ? text::plain(m->text) : QString();
    replying_ = true;
    Q_EMIT replyChanged();
    setDraft(text);
}

void ChatSession::showSent(const QJsonObject &sent)
{
    if (closed_)
        return;     // страница ушла: сообщение покажет следующее открытие
    if (hasNewer_) {
        // ui1: окно отстало - своё сообщение к последним (оно уже в
        // хранилище: ответ ядра приходит после записи).
        toLatest();
        return;
    }
    // То же сообщение приходит и событием message: одно и то же по id.
    if (!sent.isEmpty())
        onMessage(jid_, sent);
}

void ChatSession::resend(const QString &id)
{
    const MessageRow *m = messages_->find(id);
    if (!m || !m->canResend())
        return;
    const QString chat = m->chat.isEmpty() ? jid_ : m->chat;
    // Снова в очередь ядра тем же id: строка станет «ещё не ушло» событием
    // message_update.
    beginCall();
    ChatSession *self = this;
    client_->resend(chat, id, this, [self](const Reply &r) {
        if (!r.ok) {
            // Ответ ядра - по-русски, где он известен (text::resendFailedText).
            Log::fail(QStringLiteral("chat"), QStringLiteral("повторная отправка"), r.error);
            self->report(QStringLiteral("Не отправилось"), r.notConnected() ? QStringLiteral("Нет соединения с WhatsApp.")
                                                                            : text::resendFailedText(r.error));
        }
        self->endCall();
    });
}

QStringList ChatSession::menuActions(const QString &id) const
{
    QStringList out;
    const MessageRow *m = messages_->find(id);
    if (!m || m->isSystem())
        return out;
    // Неотправленное у собеседника не появилось: ни ответа на него, ни
    // реакции, ни пересылки, ни сведений - «повторить отправку» первым, если
    // ядро может отправить его снова (canResend: запись в очереди).
    const bool failed = m->sendFailed();
    if (m->canResend())
        out << QStringLiteral("resend");
    if (m->canReply() && !failed)
        out << QStringLiteral("reply") << QStringLiteral("react");
    if (!m->text.isEmpty())
        out << QStringLiteral("copy");
    if (m->canReply() && !failed)
        out << QStringLiteral("forward");
    if (m->canEdit())
        out << QStringLiteral("edit");
    out << QStringLiteral("delete");
    if (m->canDeleteForEveryone())
        out << QStringLiteral("revoke");
    // ui1 (Sup: «Info» у своих в группе) - кто получил и прочитал.
    if (m->fromMe && group_ && m->kind != QLatin1String("deleted") && !failed)
        out << QStringLiteral("info");
    return out;
}

void ChatSession::beginCall()
{
    ++callsPending_;
}

void ChatSession::endCall()
{
    if (callsPending_ > 0)
        --callsPending_;
    deleteWhenIdle();
}

void ChatSession::deleteWhenIdle()
{
    if (released_ && mediaPending_ == 0 && callsPending_ == 0)
        deleteLater();
}

void ChatSession::presence(const QString &state)
{
    client_->sendPresence(jid_, state, this, [](const Reply &r) {
        if (!r.ok)
            Log::write(QStringLiteral("chat"), r.error);
    });
}

void ChatSession::say(const QString &what, const Reply &reply)
{
    Log::fail(QStringLiteral("chat"), what, reply.error);
    report(what, reply.notConnected() ? QStringLiteral("Нет соединения с WhatsApp.") : reply.error);
}

void ChatSession::report(const QString &title, const QString &text)
{
    if (closed_) {
        // Страницы уже нет (ушли, пока шло): всё равно сказать - диалогом
        // приложения, как статический Say() C#.
        session_->showFailure(title, text);
        return;
    }
    Q_EMIT failed(title, text);
}

// ----- ответ и правка -----

void ChatSession::startReply(const QString &id)
{
    const MessageRow *m = messages_->find(id);
    if (!m || !m->canReply())
        return;
    editingId_.clear();
    replyToId_ = id;
    replyTitle_ = QStringLiteral("Ответ ")
                + (m->fromMe ? QStringLiteral("себе")
                             : m->senderName.isEmpty() ? text::Names::get(m->sender.isEmpty() ? jid_ : m->sender)
                                                       : m->senderName);
    replyText_ = text::quotePreview(m->kind, m->text);
    replying_ = true;
    Q_EMIT replyChanged();
}

void ChatSession::startEdit(const QString &id)
{
    const MessageRow *m = messages_->find(id);
    if (!m || !m->canEdit())
        return;
    const QString text = m->text;
    replyToId_.clear();
    editingId_ = id;
    replyTitle_ = QStringLiteral("Изменение сообщения");
    replyText_ = text::plain(text);
    replying_ = true;
    Q_EMIT replyChanged();
    setDraft(text);
}

void ChatSession::cancelReply()
{
    closeReply();
}

void ChatSession::closeReply()
{
    if (!editingId_.isEmpty())
        setDraft(QString());
    replyToId_.clear();
    editingId_.clear();
    updateCanSend();    // ui1: правки больше нет - «отправить» снова о полосе
    if (!replying_)
        return;
    replying_ = false;
    replyTitle_.clear();
    replyText_.clear();
    Q_EMIT replyChanged();
}

// ----- действия над сообщениями -----

void ChatSession::react(const QString &id, const QString &emoji)
{
    const MessageRow *m = messages_->find(id);
    if (!m)
        return;
    // Та же реакция второй раз - снять.
    const QString chosen = emoji == m->myReaction() ? QString() : emoji;
    client_->react(m->chat.isEmpty() ? jid_ : m->chat, m->id, m->fromMe, m->sender, chosen, this,
                   [](const Reply &r) {
        if (!r.ok)
            Log::write(QStringLiteral("chat"), QStringLiteral("реакция: ") + r.error);
    });
}

void ChatSession::deleteMessage(const QString &id, bool forEveryone)
{
    const MessageRow *m = messages_->find(id);
    if (!m)
        return;
    ChatSession *self = this;
    beginCall();
    client_->deleteMessage(m->chat.isEmpty() ? jid_ : m->chat, m->id, m->fromMe, m->sender, m->ts, forEveryone,
                           this, [self](const Reply &r) {
        if (!r.ok)
            self->say(QStringLiteral("Не удалилось"), r);
        self->endCall();
    });
}

QString ChatSession::textOf(const QString &id) const
{
    const MessageRow *m = messages_->find(id);
    return m ? m->text : QString();
}

// ----- вложения -----

void ChatSession::downloadMedia(const QString &id, const std::function<void (const QString &)> &done,
                                const QString &failure, bool automatic)
{
    const MessageRow *m = messages_->find(id);
    if (!m || m->busy)
        return;
    messages_->setBusy(id, true);
    ChatSession *self = this;
    const QString chat = m->chat.isEmpty() ? jid_ : m->chat;
    const bool sticker = m->kind == QLatin1String("sticker");
    // Фото и стикеры качаются сами: их неудача запоминается (photoFailed).
    const bool shown = sticker || m->kind == QLatin1String("image");
    const ReplyHandler handler = [self, chat, id, shown, sticker, done, failure](const Reply &r) {
        self->queued_.remove(id);
        self->messages_->setBusy(id, false);
        // ui2: остановили «✕» - не неудача: без диалога и без отметки «не
        // скачалось» до перезапуска, в пузыре - «повторить».
        const bool cancelled = self->cancelled_.remove(id);
        if ((!r.ok || r.text().isEmpty()) && cancelled) {
            self->messages_->setFailed(id, true);
            Log::write(QStringLiteral("chat"), QStringLiteral("загрузка остановлена"));
            return;
        }
        if (!r.ok || r.text().isEmpty()) {
            // ui1: в пузыре - «повторить» вместо «скачать».
            self->messages_->setFailed(id, true);
            // Обрыв связи - не приговор: после переподключения пусть качается.
            if (shown && self->client_->isOpen())
                self->session_->notePhotoFailed(chat, id);
            if (failure.isEmpty())
                Log::write(QStringLiteral("chat"), (sticker ? QStringLiteral("стикер не скачался: ")
                                                            : QStringLiteral("фото не скачалось: ")) + r.error);
            else
                self->say(failure, r);
            return;
        }
        const QString path = r.text();
        self->messages_->setMediaPath(id, path);
        if (done)
            done(path);
    };
    // Само - в своей очереди и только пока чат открыт; нажатое - в очереди
    // того, о чём попросил человек. Само телефон о повторной выгрузке не
    // просит - и стикер тоже: его теперь скачивает нажатие (openMedia, с
    // просьбой к телефону), как фото; иначе каждый истёкший стикер давней
    // переписки, мелькнувший на экране, был бы просьбой к телефону.
    if (automatic) {
        // ui2: пока ждёт очереди - отзывается «✕» альбома (cancelTransfer).
        const JobTicket ticket = makeJobTicket();
        queued_.insert(id, ticket);
        client_->prefetchMedia(chat, id, alive_, this, handler, false, ticket);
    } else {
        client_->downloadMedia(chat, id, this, handler);
    }
}

void ChatSession::openMedia(const QString &id)
{
    const MessageRow *m = messages_->find(id);
    if (!m)
        return;
    const QString kind = m->kind;
    // ui1 (Sup tapMedia): не скачалось - нажатие качает снова, здесь же.
    // Стикер без файла - тоже, и не дожидаясь неудачи: само качающееся
    // телефон о повторной выгрузке не просит (WA_DL_NO_REUPLOAD), а нажатие -
    // просьба человека (wa_download_media), и стикер с истёкшей ссылкой так
    // ещё можно получить.
    if (m->mediaPath.isEmpty() && !m->busy
        && ((m->failed && kind == QLatin1String("image")) || kind == QLatin1String("sticker"))) {
        retryMedia(id);
        return;
    }
    if (kind == QLatin1String("image")) {
        // Качает сама страница просмотра (PhotoPage), как в C#.
        Q_EMIT photoRequested(id);
    } else if (kind == QLatin1String("video") || kind == QLatin1String("gif") || kind == QLatin1String("ptv")) {
        Q_EMIT videoRequested(id);
    } else if (kind == QLatin1String("ptt") || kind == QLatin1String("audio")) {
        Q_EMIT voiceRequested(id);
    } else if (kind == QLatin1String("document")) {
        // Открывает система: своего просмотрщика документов нет и быть не
        // может (так же в Lovit).
        ChatSession *self = this;
        downloadMedia(id, [self](const QString &path) { Q_EMIT self->documentReady(path); },
                      QStringLiteral("Документ не открыть"), false);
    } else if (kind == QLatin1String("location") || kind == QLatin1String("live_location")) {
        const QJsonObject e = m->extraObject();
        if (e.isEmpty())
            return;
        const QString name = json::str(e, "name");
        Q_EMIT mapRequested(json::real(e, "lat"), json::real(e, "lon"),
                            name.isEmpty() ? QStringLiteral("Место") : name);
    }
}

void ChatSession::wantPhoto(const QString &id)
{
    // Превью в сообщении крошечное (JPEG на пару килобайт), и на нём одном
    // фотография выглядит мылом - качаем саму, если разрешено и есть связь.
    // Каждую - один раз за открытие: неудача не повторяется на каждой
    // перестройке пузыря, а сама - и при следующих открытиях
    // (WaSession::photoFailed).
    const MessageRow *m = messages_->find(id);
    if (!m || m->kind != QLatin1String("image") || !m->mediaPath.isEmpty() || m->busy)
        return;
    // ui1: не скачавшееся раньше (до перезапуска) - сразу «повторить» в пузыре.
    if (session_->photoFailed(m->chat.isEmpty() ? jid_ : m->chat, id)) {
        messages_->setFailed(id, true);
        return;
    }
    if (!session_->settings() || !session_->settings()->autoPhotos() || !client_->isOpen())
        return;
    if (photosAsked_.contains(id))
        return;
    photosAsked_.insert(id);
    downloadMedia(id, std::function<void (const QString &)>(), QString(), true);
}

// ===== медиа: стикеры и голосовые =====

void ChatSession::wantMedia(const QString &id)
{
    const MessageRow *m = messages_->find(id);
    if (!m)
        return;
    if (m->kind == QLatin1String("sticker"))
        wantSticker(id);
    else
        wantPhoto(id);
}

void ChatSession::wantSticker(const QString &id)
{
    // Стикер без файла показывает своё превью; сам качается всегда, без
    // настройки (как ShowStickerAsync в C#), но только при связи - и, как
    // фото, один раз за открытие, а неудачный - до перезапуска
    // (WaSession::photoFailed).
    const MessageRow *m = messages_->find(id);
    if (!m || m->kind != QLatin1String("sticker") || !m->mediaPath.isEmpty() || m->busy)
        return;
    // ui1: не скачавшийся раньше - «повторить» (нажатие) вместо превью.
    if (session_->photoFailed(m->chat.isEmpty() ? jid_ : m->chat, id)) {
        messages_->setFailed(id, true);
        return;
    }
    if (!client_->isOpen())
        return;
    if (stickersAsked_.contains(id))
        return;
    stickersAsked_.insert(id);
    downloadMedia(id, std::function<void (const QString &)>(), QString(), true);
}

bool ChatSession::isOpus(const MessageRow &m)
{
    return opusAudio(m.kind, m.mime);
}

void ChatSession::prepareVoice(const QString &id)
{
    // Голосовое ядро расшифровывает и перекладывает из Ogg/Opus в WAV:
    // системный проигрыватель ни на 8.1, ни на «десятке» Opus не играет.
    // Музыка (mp3, m4a) играется как есть.
    const MessageRow *m = messages_->find(id);
    if (!m || m->busy)
        return;
    voiceWanted_ = id;
    messages_->setBusy(id, true);
    const QString chat = m->chat.isEmpty() ? jid_ : m->chat;
    const bool opus = isOpus(*m);
    ChatSession *self = this;
    const ReplyHandler done = [self, id, opus](const Reply &r) {
        self->messages_->setBusy(id, false);
        // Пока качалось, нажали другое (или ушли) - это уже не нужно.
        const bool wanted = self->voiceWanted_ == id;
        // ui2: загрузку остановили «✕» пузыря (cancelTransfer) - не неудача.
        const bool cancelled = self->cancelled_.remove(id);
        if (!r.ok || r.text().isEmpty()) {
            if (wanted)
                self->voiceWanted_.clear();
            if (cancelled)
                Log::write(QStringLiteral("chat"), QStringLiteral("загрузка голосового остановлена"));
            else if (wanted)
                self->say(QStringLiteral("Не воспроизвести"), r);
            return;
        }
        if (!wanted)
            return;
        Q_EMIT self->voiceReady(id, r.text(), opus ? QStringLiteral("audio/wav") : QString());
    };
    if (opus)
        client_->voiceWav(chat, id, this, done);
    else
        client_->downloadMedia(chat, id, this, done);
}

void ChatSession::voiceStopped()
{
    voiceWanted_.clear();
}

// ===================================================== отправка вложений

void ChatSession::release()
{
    // Начатое - вложение, текст, правка, удаление - доходит до ядра и без
    // страницы (в C# страница жила, пока ждала ответа ядра), неудача
    // говорится приложением (report), объект удаляется после последнего.
    released_ = true;
    deleteWhenIdle();
}

QString ChatSession::attachmentKind(const QString &fileName, bool asDocument)
{
    if (asDocument)
        return QStringLiteral("document");
    const int dot = fileName.lastIndexOf(QLatin1Char('.'));
    const QString extension = dot >= 0 ? fileName.mid(dot).toLower() : QString();
    if (oneOf(extension, kImageExtensions, int(sizeof(kImageExtensions) / sizeof(kImageExtensions[0]))))
        return QStringLiteral("image");
    if (oneOf(extension, kVideoExtensions, int(sizeof(kVideoExtensions) / sizeof(kVideoExtensions[0]))))
        return QStringLiteral("video");
    return QStringLiteral("document");
}

OutgoingMedia ChatSession::beginOutgoing(const QString &kind, const QString &caption, const QString &failure)
{
    OutgoingMedia m;
    m.kind = kind;
    m.caption = caption;
    m.quotedId = replyToId_;
    m.failure = failure;
    ++mediaPending_;
    if (!caption.isEmpty()) {
        ++captionsPending_;
        updateCanSend();
    }
    // Полоса загрузки - с выбора файла до ответа ядра (LoadingBar в C#).
    beginLoading();
    return m;
}

OutgoingMedia ChatSession::beginAttachment(const QString &fileName, bool asDocument)
{
    // Фото и видео - как фото и видео, с подписью из строки ввода;
    // остальное - документом, без подписи.
    const QString kind = attachmentKind(fileName, asDocument);
    const bool visual = kind == QLatin1String("image") || kind == QLatin1String("video");
    OutgoingMedia m = beginOutgoing(kind, visual ? draft_.trimmed() : QString(),
                                    QStringLiteral("Вложение не отправилось"));
    m.fileName = fileName;
    return m;
}

OutgoingMedia ChatSession::beginVoice(qint64 recordedMs)
{
    OutgoingMedia m = beginOutgoing(QStringLiteral("ptt"), QString(), QStringLiteral("Голосовое не отправилось"));
    m.recordedMs = recordedMs;
    return m;
}

void ChatSession::sendMedia(const OutgoingMedia &m)
{
    if (m.kind != QLatin1String("ptt")) {
        deliverMedia(m);
        return;
    }
    if (!m.wav) {
        // M4A (WAV записать не дали): телефоны его играют, хоть голосовое и
        // не «родное». Длина - записанное (в C# сюда попадал 0: запись к
        // этому мигу уже остановлена, и её Elapsed обнулялся).
        OutgoingMedia voice = m;
        voice.mime = QStringLiteral("audio/mp4");
        voice.seconds = qRound64(m.recordedMs / 1000.0);
        deliverMedia(voice);
        return;
    }
    // Голосовые WhatsApp - только Ogg/Opus, а кодировать Opus система не
    // умеет: WAV перекладывает ядро (wa_voice_encode, рабочий поток), рядом.
    const QString ogg = media::outboxSibling(m.path, QStringLiteral(".ogg"));
    ChatSession *self = this;
    client_->encodeVoice(m.path, ogg, this, [self, m, ogg](const Reply &r) {
        if (!r.ok) {
            self->finishOutgoing(m);
            self->say(m.failure, r);
            return;
        }
        const QJsonObject encoded = r.object();
        // Запись больше не нужна - уходит Ogg (как file.DeleteAsync() в C#).
        if (!QFile::remove(m.path))
            Log::write(QStringLiteral("chat"), QStringLiteral("запись голосового не удалилась"));
        OutgoingMedia voice = m;
        voice.path = ogg;
        voice.wav = false;
        voice.mime = QStringLiteral("audio/ogg; codecs=opus");
        voice.seconds = json::num(encoded, "seconds");
        voice.waveform = json::str(encoded, "waveform");
        self->deliverMedia(voice);
    });
}

QJsonObject ChatSession::mediaRequest(const OutgoingMedia &m) const
{
    // docs/core-api.md, wa_send_media; пустое - как в C# (Json.Builder клал
    // и пустые строки).
    QJsonObject q;
    q.insert(QStringLiteral("chat"), jid_);
    q.insert(QStringLiteral("kind"), m.kind);
    q.insert(QStringLiteral("path"), m.path);
    q.insert(QStringLiteral("quotedId"), m.quotedId);
    q.insert(QStringLiteral("mime"), m.mime);
    if (m.kind == QLatin1String("ptt")) {
        q.insert(QStringLiteral("seconds"), double(m.seconds));
        if (!m.waveform.isEmpty())
            q.insert(QStringLiteral("waveform"), m.waveform);
        return q;
    }
    q.insert(QStringLiteral("caption"), m.caption);
    q.insert(QStringLiteral("fileName"), m.fileName);
    if (m.kind == QLatin1String("video")) {
        // Превью видео ядро само сделать не может (нужен разбор видео) - его
        // и размеры даёт система (страница).
        q.insert(QStringLiteral("seconds"), double(m.seconds));
        q.insert(QStringLiteral("width"), m.width);
        q.insert(QStringLiteral("height"), m.height);
        if (!m.thumbPath.isEmpty())
            q.insert(QStringLiteral("thumbPath"), m.thumbPath);
    }
    return q;
}

void ChatSession::deliverMedia(const OutgoingMedia &m)
{
    // В журнал - вид и размеры, без имён файлов и подписи.
    QString note = QStringLiteral("отправка вложения: ") + m.kind;
    if (m.kind == QLatin1String("video"))
        note += QLatin1Char(' ') + QString::number(m.width) + QLatin1Char('x') + QString::number(m.height)
              + QStringLiteral(", ") + QString::number(m.seconds) + QStringLiteral(" с")
              + (m.thumbPath.isEmpty() ? QStringLiteral(", без превью") : QStringLiteral(", с превью"));
    else if (m.kind == QLatin1String("ptt"))
        note += QLatin1Char(' ') + m.mime + QStringLiteral(", ") + QString::number(m.seconds) + QStringLiteral(" с");
    Log::write(QStringLiteral("chat"), note);
    ChatSession *self = this;
    // Ответ - строка «ещё не ушло» с самим файлом (выгружает ядро потом, само):
    // очередь отправки, по порядку с текстами и другими файлами.
    client_->sendMedia(mediaRequest(m), this, [self, m](const Reply &r) {
        self->finishOutgoing(m);
        if (!r.ok) {
            // Ядро не взяло (файла нет, нет учётной записи): подпись остаётся.
            self->say(m.failure, r);
            return;
        }
        if (!self->closed_) {
            // Подпись ушла - из строки ввода (если её не переписали); ответ,
            // на который это было, закрыт (начатый после - нет).
            if (!m.caption.isEmpty() && self->draft_.trimmed() == m.caption)
                self->setDraft(QString());
            if (!m.quotedId.isEmpty() && self->replyToId_ == m.quotedId)
                self->closeReply();
        }
        self->showSent(r.object());
    });
}

void ChatSession::finishOutgoing(const OutgoingMedia &m)
{
    endLoading();
    if (!m.caption.isEmpty() && captionsPending_ > 0) {
        --captionsPending_;
        updateCanSend();
    }
    if (mediaPending_ > 0)
        --mediaPending_;
    deleteWhenIdle();
}

void ChatSession::mediaFailed(const OutgoingMedia &m, const QString &error)
{
    finishOutgoing(m);
    Log::fail(QStringLiteral("chat"), m.failure, error);
    report(m.failure, error);
}

// ===================================================== запись голосового

void ChatSession::setRecord(bool shown, bool active, const QString &time, const QString &hint)
{
    if (shown == recordShown_ && active == recordActive_ && time == recordTime_ && hint == recordHint_)
        return;
    recordShown_ = shown;
    recordActive_ = active;
    recordTime_ = time;
    recordHint_ = hint;
    Q_EMIT recordChanged();
}

void ChatSession::endRecordingUi()
{
    // Панель - прочь, строка ввода - обратно, значок - обычным цветом.
    setRecord(false, false, recordTime_, recordHint_);
}

void ChatSession::recordPressed()
{
    recordCancelled_ = false;
    recordTip_.stop();
    recordClock_.stop();
    recordClockStart_.invalidate();
    setRecord(true, true, QStringLiteral("0:00"), QStringLiteral("‹ проведите, чтобы отменить"));
}

void ChatSession::recordStarted()
{
    if (!recordActive_ || closed_)
        return;
    recordClockStart_.start();
    recordClock_.start();
    presence(QStringLiteral("recording"));
}

void ChatSession::recordFailed(const QString &error, bool denied)
{
    recordClock_.stop();
    recordClockStart_.invalidate();
    endRecordingUi();
    Log::fail(QStringLiteral("chat"), QStringLiteral("запись голосового"), error);
    report(QStringLiteral("Не записать голосовое"),
           denied ? QStringLiteral("Приложению не дали микрофон. Разрешите его в настройках конфиденциальности.")
                  : error);
}

void ChatSession::recordMoved(double dx)
{
    if (!recordActive_ || recordCancelled_)
        return;
    if (dx > kRecordCancelPx) {
        recordCancelled_ = true;
        setRecord(recordShown_, recordActive_, recordTime_, QStringLiteral("отменено"));
    }
}

ChatSession::RecordEnd ChatSession::recordReleased(qint64 *recorded)
{
    const bool started = recordClockStart_.isValid();
    const qint64 ms = started ? recordClockStart_.elapsed() : 0;
    if (recorded)
        *recorded = ms;
    recordClock_.stop();
    recordClockStart_.invalidate();
    endRecordingUi();
    presence(QStringLiteral("paused"));
    if (!started)
        return RecordNotStarted;
    if (recordCancelled_)
        return RecordCancelled;
    if (ms < kRecordMinMs) {
        // Короткое касание: подсказать, как записывать.
        setRecord(true, false, QString(), QStringLiteral("держите, чтобы записать, отпустите — отправить"));
        recordTip_.start();
        return RecordTooShort;
    }
    return RecordSend;
}

// ===================================================== ui1: переход к сообщению

QString ChatSession::pageTarget(const QString &parameter, bool back, QString *jid)
{
    const int split = parameter.indexOf(QLatin1Char('\n'));
    if (jid)
        *jid = split >= 0 ? parameter.left(split) : parameter;
    // «Назад» к странице, открытой у сообщения, - к последним: окно у него и
    // вспышка уже были, а человек мог уйти к последним («↓»).
    if (back || split < 0)
        return QString();
    return parameter.mid(split + 1);
}

void ChatSession::openAt(const QString &id)
{
    if (id.isEmpty()) {
        open();
        return;
    }
    // Как open(), но первая страница - окно вокруг сообщения.
    loadHeader();
    jumpTo(id);
    if (group_)
        loadGroup();
    wasOpen_ = client_->isOpen();
    if (wasOpen_)
        subscribePresence();
}

void ChatSession::jumpTo(const QString &id)
{
    if (id.isEmpty() || closed_)
        return;
    if (messages_->indexOf(id) >= 0) {
        // Уже в окне: прокрутка и вспышка (у альбома - его первой строки).
        const QString lead = messages_->leadOf(id);
        flash(lead);
        Q_EMIT jumped(lead);
        return;
    }
    // Sup MessageModel::jumpTo: окно вокруг него, прежнее чтение - не в счёт.
    const int generation = ++generation_;
    jumping_ = true;
    beginLoading();
    ChatSession *self = this;
    client_->getMessagesAround(jid_, id, kAroundBefore, kPageSize, this, [self, generation, id](const Reply &r) {
        self->endLoading();
        if (generation != self->generation_)
            return;
        self->jumping_ = false;
        if (!r.ok) {
            Log::fail(QStringLiteral("chat"), QStringLiteral("переход к сообщению"), r.error);
            return;
        }
        const QJsonArray page = r.array();
        if (page.isEmpty()) {
            // Его нет в хранилище (цитата из давнего, не пришедшего с историей).
            Log::write(QStringLiteral("chat"), QStringLiteral("переход: сообщения нет в хранилище"));
            if (self->messages_->isEmpty())
                self->loadLatest(false);    // открывали у него - тогда как обычно
            return;
        }
        self->applyAround(id, page);
    });
}

void ChatSession::applyAround(const QString &id, const QJsonArray &page)
{
    // От новых к старым: новее него - до него, старше - после.
    int at = -1;
    for (int i = 0; i < page.size(); ++i) {
        if (json::str(page.at(i).toObject(), "id") == id) {
            at = i;
            break;
        }
    }
    const int newer = at >= 0 ? at : 0;
    const int older = at >= 0 ? page.size() - 1 - at : page.size();
    // Новее пришла целая страница - за ней могут быть ещё: окно отстало.
    setHasNewer(newer >= int(kPageSize));
    noMoreOlder_ = older < int(kAroundBefore);
    messages_->reset(page);
    setEmptyHint(messages_->isEmpty());
    // Sup MessageView::flash: row = leader(row) - ведомая строка альбома пуста
    // (высота 0), к ней не прокрутить и не мигнуть.
    QString lead = messages_->leadOf(id);
    if (lead.isEmpty())
        lead = id;
    flash(lead);
    Q_EMIT jumped(lead);
    // Последние в окне - прочитаны; отстало - нет (setHasNewer, markReadIfShown).
    if (!hasNewer_)
        markRead_.start();
}

void ChatSession::setHasNewer(bool value)
{
    if (value == hasNewer_)
        return;
    hasNewer_ = value;
    Q_EMIT newerChanged();
    // ui1: окно дошло до последних (страницами снизу, «↓», своя отправка):
    // теперь новое показано - «прочитано».
    if (!hasNewer_ && !closed_)
        markRead_.start();
}

void ChatSession::flash(const QString &id)
{
    messages_->setFlash(id);
    flashTimer_.start();
}

void ChatSession::loadNewer()
{
    if (!hasNewer_ || loadingNewer_ || messages_->isEmpty())
        return;
    loadingNewer_ = true;
    beginLoading();
    const MessageRow &last = messages_->at(messages_->count() - 1);
    const int generation = generation_;
    ChatSession *self = this;
    client_->getMessagesAfter(jid_, last.ts, last.id, kPageSize, this, [self, generation](const Reply &r) {
        self->loadingNewer_ = false;
        self->endLoading();
        if (!r.ok) {
            Log::fail(QStringLiteral("chat"), QStringLiteral("новые сообщения"), r.error);
            return;
        }
        if (generation != self->generation_)
            return;     // окно сменилось, пока ждали
        const QJsonArray page = r.array();
        // Снизу, от старых к новым: видимое остаётся на месте.
        self->messages_->appendNewer(page);
        if (page.size() < int(kPageSize))
            self->setHasNewer(false);   // дошли до последних
    });
}

void ChatSession::scrolledNearEnd()
{
    if (hasNewer_)
        loadNewer();
}

void ChatSession::toLatest()
{
    if (!hasNewer_) {
        scrollToEnd();
        return;
    }
    loadLatest(false);
}

void ChatSession::scrolledNearTop(bool intermediate, bool veryTop)
{
    // Sup messageview: хранилище - за экран до верха, телефон - только у
    // самого верха.
    if (!noMoreOlder_)
        loadOlder();
    else if (veryTop && !intermediate)
        askPhone();
}

// ===================================================== ui1: полоса вложений

QString ChatSession::inputPlaceholder() const
{
    return attachments_->isEmpty() ? QStringLiteral("сообщение") : QStringLiteral("подпись");
}

QString ChatSession::addAttachment(const QString &fileName, const QString &mime, bool asDocument)
{
    AttachmentRow row;
    row.key = QStringLiteral("a") + QString::number(++attachmentSerial_);
    row.name = fileName;
    row.kind = attachmentKind(fileName, asDocument);
    row.mime = mime;
    attachments_->append(row);
    Q_EMIT attachmentsChanged();
    updateCanSend();
    return row.key;
}

void ChatSession::attachmentReady(const QString &key, const QString &path, const QString &thumb,
                                  qint64 seconds, int width, int height)
{
    const AttachmentRow *known = attachments_->find(key);
    if (!known || closed_) {
        // Убрали, пока копировалось (или чат закрыт): копия не нужна.
        if (!path.isEmpty())
            QFile::remove(path);
        if (!thumb.isEmpty() && thumb != path)
            QFile::remove(thumb);
        return;
    }
    AttachmentRow row = *known;
    row.path = path;
    // Плитка: само фото; у видео - его превью.
    row.thumb = row.kind == QLatin1String("image") ? path : thumb;
    row.seconds = seconds;
    row.width = width;
    row.height = height;
    attachments_->update(row);
    updateCanSend();
}

void ChatSession::attachmentFailed(const QString &key, const QString &error)
{
    if (!attachments_->remove(key))
        return;
    Q_EMIT attachmentsChanged();
    updateCanSend();
    Log::fail(QStringLiteral("chat"), QStringLiteral("файл не добавить"), error);
    report(QStringLiteral("Файл не добавить"), error);
}

void ChatSession::removeAttachment(const QString &key)
{
    const AttachmentRow *row = attachments_->find(key);
    if (!row)
        return;
    if (!row->path.isEmpty())
        QFile::remove(row->path);
    if (!row->thumb.isEmpty() && row->thumb != row->path)
        QFile::remove(row->thumb);
    attachments_->remove(key);
    Q_EMIT attachmentsChanged();
    updateCanSend();
}

void ChatSession::dropAttachmentFiles()
{
    if (attachments_->isEmpty())
        return;
    const QVector<AttachmentRow> rows = attachments_->rows();
    for (int i = 0; i < rows.size(); ++i) {
        if (!rows.at(i).path.isEmpty())
            QFile::remove(rows.at(i).path);
        if (!rows.at(i).thumb.isEmpty() && rows.at(i).thumb != rows.at(i).path)
            QFile::remove(rows.at(i).thumb);
    }
    attachments_->clear();
    Q_EMIT attachmentsChanged();
}

void ChatSession::sendAttachments(const QString &text, const QString &replyToRef)
{
    // Копия: send() передаёт сюда replyToId_, а его чистит closeReply() ниже.
    const QString replyTo = replyToRef;
    // Sup ConversationPage.send(): ответ с текстом - сначала сам текст, потом
    // файлы; иначе текст - подписью к первому файлу (любого вида), цитата -
    // у первого. Все - ядру сразу: очередь отправки WaClient одна и в один
    // поток, строки лягут (и уйдут) в порядке вызовов, и голосовое,
    // отправленное между ними, порядка файлов не трогает.
    const QVector<AttachmentRow> rows = attachments_->rows();
    attachments_->clear();
    Q_EMIT attachmentsChanged();
    const bool textFirst = !replyTo.isEmpty() && !text.isEmpty();
    if (textFirst) {
        setDraft(QString());
        closeReply();
        sendTextNow(text, replyTo);
    }
    for (int i = 0; i < rows.size(); ++i) {
        const AttachmentRow &a = rows.at(i);
        const bool first = i == 0;
        OutgoingMedia m = beginOutgoing(a.kind, first && !textFirst ? text : QString(),
                                        QStringLiteral("Вложение не отправилось"));
        m.quotedId = first && !textFirst ? replyTo : QString();
        m.path = a.path;
        m.fileName = a.name;
        m.mime = a.mime;
        m.seconds = a.seconds;
        m.width = a.width;
        m.height = a.height;
        if (a.kind == QLatin1String("video"))
            m.thumbPath = a.thumb;
        deliverMedia(m);
    }
}

void ChatSession::retryMedia(const QString &id)
{
    const MessageRow *m = messages_->find(id);
    if (!m)
        return;
    const QString chat = m->chat.isEmpty() ? jid_ : m->chat;
    const bool sticker = m->kind == QLatin1String("sticker");
    // Нажали сами: неудача прошлого раза больше не в счёт.
    session_->clearPhotoFailed(chat, id);
    photosAsked_.remove(id);
    stickersAsked_.remove(id);
    messages_->setFailed(id, false);
    downloadMedia(id, std::function<void (const QString &)>(),
                  sticker ? QStringLiteral("Стикер не скачался") : QStringLiteral("Фото не скачалось"), false);
}

// ===================================================== ui1: голосовые

void ChatSession::voicePosition(const QString &id, qint64 positionMs, qint64 durationMs)
{
    // Sup messageview: сыгранные полоски - сплошные, «0:12 / 0:45».
    const double pos = durationMs > 0 ? qBound(0.0, double(positionMs) / double(durationMs), 1.0) : 0.0;
    const QString time = text::duration(positionMs / 1000) + QStringLiteral(" / ") + text::duration(durationMs / 1000);
    messages_->setVoicePosition(id, pos, time);
}

void ChatSession::voiceFinished(const QString &id)
{
    messages_->setVoicePosition(id, -1.0, QString());
}

// ===================================================== ui1: смайлы

QStringList ChatSession::emojiTabs() const
{
    // Первая - «недавние» (часы), дальше - первый смайл каждой группы.
    const uint clock = 0x1F558;
    QStringList tabs;
    tabs << QString::fromUcs4(&clock, 1);
    const QVector<text::EmojiGroup> &groups = text::emojiGroups();
    for (int i = 0; i < groups.size(); ++i)
        tabs << groups.at(i).icon;
    return tabs;
}

QStringList ChatSession::emojiFor(int group) const
{
    if (group <= 0) {
        // Недавние; пока их нет - ходовые (бывшая панель C#-приложения).
        const QStringList recent = session_->settings() ? session_->settings()->recentEmoji() : QStringList();
        if (!recent.isEmpty())
            return recent;
        return fromCodes(kEmoji, int(sizeof(kEmoji) / sizeof(kEmoji[0])));
    }
    const QVector<text::EmojiGroup> &groups = text::emojiGroups();
    return group - 1 < groups.size() ? groups.at(group - 1).emoji : QStringList();
}

void ChatSession::setEmojiGroup(int value)
{
    const int last = text::emojiGroups().size();
    const int group = qBound(0, value, last);
    if (group == emojiGroup_)
        return;
    emojiGroup_ = group;
    Q_EMIT emojiChanged();
}

void ChatSession::emojiPicked(const QString &emoji)
{
    Settings *settings = session_->settings();
    if (emoji.isEmpty() || !settings)
        return;
    QStringList recent = settings->recentEmoji();
    recent.removeAll(emoji);
    recent.prepend(emoji);
    while (recent.size() > int(text::kRecentEmoji))
        recent.removeLast();
    settings->setRecentEmoji(recent);
    // Открытые «недавние» не перестраиваются под пальцем - до смены вкладки.
}

void ChatSession::setPhoneTimeout(int ms)
{
    phoneTimeout_.setInterval(ms);
}

// ===================================================== ui2: стикеры

void ChatSession::setStickerTab(bool on)
{
    if (on == stickerTab_)
        return;
    stickerTab_ = on;
    Q_EMIT stickerTabChanged();
    Q_EMIT stickersStateChanged();
    if (on)
        loadStickers();
}

void ChatSession::stickerPanelShown()
{
    // Панель снова на экране: пока её не было, в чатах могли прийти стикеры.
    if (stickerTab_)
        loadStickers();
}

void ChatSession::loadStickers()
{
    if (closed_)
        return;
    const int generation = ++stickersGeneration_;
    ChatSession *self = this;
    client_->getStickers(StickerModel::kLimit, this, [self, generation](const Reply &r) {
        if (generation != self->stickersGeneration_)
            return;     // перечитали, пока ждали: это уже не последнее
        if (!r.ok) {
            Log::fail(QStringLiteral("chat"), QStringLiteral("стикеры панели"), r.error);
            return;
        }
        // Подсказка «пусто» лежит поверх сетки: сказать о ней при каждой
        // смене - и когда список из пустого стал непустым (иначе текст так и
        // висел бы над стикерами и ловил нажатия).
        const bool hint = self->stickersHint();
        self->stickers_->setRows(r.array());
        self->stickersLoaded_ = true;
        if (self->stickersHint() != hint)
            Q_EMIT self->stickersStateChanged();
    });
}

void ChatSession::sendStickerAt(int row)
{
    sendSticker(stickers_->pathAt(row));
}

void ChatSession::sendSticker(const QString &path)
{
    if (readOnly_ || path.isEmpty() || closed_)
        return;
    // Ответ на сообщение - цитатой у стикера (Sup: sendMedia с quotedId);
    // при правке стикер уходит сам по себе, правка остаётся.
    const QString replyTo = replyToId_;
    if (!replyTo.isEmpty())
        closeReply();
    beginCall();
    ChatSession *self = this;
    client_->sendSticker(jid_, path, replyTo, this, [self, replyTo](const Reply &r) {
        if (!r.ok) {
            // Ядро не взяло (файла нет, не WebP): цитата - обратно, если свободно.
            if (!self->closed_ && !replyTo.isEmpty() && !self->replying_ && self->draft_.isEmpty())
                self->startReply(replyTo);
            self->say(QStringLiteral("Стикер не отправился"), r);
        } else {
            self->showSent(r.object());
        }
        self->endCall();
    });
}

// ===================================================== ui2: ход передач

void ChatSession::onProgress(const QString &chat, const QString &id, qint64 done, qint64 total)
{
    const MessageRow *m = messages_->find(id);
    if (!m || (chat != jid_ && m->chat != chat))
        return;
    messages_->setProgress(id, done, total);
}

void ChatSession::cancelTransfer(const QString &id)
{
    const MessageRow *m = messages_->find(id);
    if (!m)
        return;
    const QString chat = m->chat.isEmpty() ? jid_ : m->chat;
    // Что идёт или ждёт: у первой строки альбома - все его фото.
    const QStringList ids = messages_->transfersOf(id);
    int withdrawn = 0;
    for (int i = 0; i < ids.size(); ++i) {
        const QString target = ids.at(i);
        // Само качающееся, ещё ждущее очереди: ядро о нём не знает (его
        // отмена ответила бы 0, и фото скачалось бы потом). Отзывается здесь:
        // в ядро не пойдёт и ответа не будет - пузырь сразу как у
        // остановленной загрузки, «повторить».
        if (withdrawJob(queued_.value(target))) {
            queued_.remove(target);
            messages_->setBusy(target, false);
            messages_->setFailed(target, true);
            ++withdrawn;
            continue;
        }
        // Загрузку ядро обрывает ошибкой 499: её неудача - не для диалога.
        cancelled_.insert(target);
        ChatSession *self = this;
        client_->cancelTransfer(chat, target, this, [self, target](const Reply &r) {
            if (!r.ok) {
                self->cancelled_.remove(target);
                Log::fail(QStringLiteral("chat"), QStringLiteral("остановить передачу"), r.error);
                return;
            }
            if (r.value != 1) {
                // Уже не остановить (файл выгружен, сообщение уходит) или
                // ничего не шло: ждём конца передачи как обычно.
                self->cancelled_.remove(target);
                Log::write(QStringLiteral("chat"), QStringLiteral("передачу уже не остановить"));
                return;
            }
            // Остановлена выгрузка (не загрузка - её ответа ждать нечего):
            // её конец скажет ядро строкой «отправка отменена».
            const MessageRow *row = self->messages_->find(target);
            if (!row || !row->busy)
                self->cancelled_.remove(target);
        });
    }
    if (withdrawn > 0)
        Log::write(QStringLiteral("chat"), QStringLiteral("не начатые загрузки отозваны: ") + QString::number(withdrawn));
}

} // namespace wa
