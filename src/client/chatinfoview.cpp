#include "pch_qt.h"
#include "chatinfoview.h"

#include <QtCore/QDateTime>
#include <QtCore/QJsonArray>
#include <QtCore/QStringList>

#include <algorithm>

#include "avatarcache.h"
#include "session.h"
#include "json/jsonread.h"
#include "log/log.h"
#include "text/formats.h"
#include "text/names.h"
#include "wa/waclient.h"

namespace wa {
namespace {

// Ui/Palette.cs C#: десять цветов, номер - из хэша jid по кодовым единицам
// UTF-16 (h·31 + c, как string-хэш C#-приложения). Беззнаковое умножение -
// тот же перенос битов, что unchecked в C#, без переполнения int.
const quint32 kPalette[] = {
    0xFF1BA1E2, 0xFF339933, 0xFFE51400, 0xFFF09609, 0xFFA200FF,
    0xFF00ABA9, 0xFFD80073, 0xFF8CBF26, 0xFF6A00FF, 0xFFA05000
};

quint32 paletteFor(const QString &jid)
{
    quint32 hash = 0;
    for (int i = 0; i < jid.size(); ++i)
        hash = hash * 31u + jid.at(i).unicode();
    return kPalette[(hash & 0x7fffffffu) % 10u];
}

// ui1: участник, у которого нет ни имени, ни номера (LID без имени).
QString unnamedText()
{
    return QStringLiteral("участник без номера");
}

} // namespace

ChatInfoView::ChatInfoView(WaSession *session, const QString &jid, QObject *parent)
    : QObject(parent)
    , session_(session)
    , jid_(jid)
    , group_(jid.endsWith(QLatin1String("@g.us")))
    , hasAbout_(false)
    , mutedUntil_(0)
    , archived_(false)
    , members_(new MemberModel(session->avatars(), this))
    , gone_(false)
    , fullAvatar_(false)
    , aboutAsked_(false)
    , aboutFresh_(false)
    , callNumber_(callNumberOf(jid))
    , canCall_(false)
    , commonGroups_(new MemberModel(session->avatars(), this))
    , freshAvatar_(false)
{
    // ui2: общие группы - со значком группы под аватаркой.
    commonGroups_->setPlaceholder(0xE125);
    // Пока ядро не ответило - то, что знает список чатов.
    title_ = session_->chatTitle(jid_);
    if (const ChatRow *row = session_->findChat(jid_)) {
        mutedUntil_ = row->mutedUntil;
        archived_ = row->archived;
    }
    // ui1: у чата LID номера нет - цифры LID номером не показываем.
    phoneText_ = group_ ? QStringLiteral("группа")
               : text::shownNumber(jid_).isEmpty() ? QStringLiteral("номер скрыт")
               : text::phone(jid_);
    // ui1 (Sup smallAvatar): маленькая картинка из списка чатов, пока
    // большой нет; кэш спросит её сам, если ещё не знает.
    AvatarCache *avatars = session_->avatars();
    avatar_ = avatars->path(jid_);
    connect(avatars, &AvatarCache::changed, this, [this, avatars](const QString &jid) {
        if (jid != jid_ || fullAvatar_)
            return;
        const QString path = avatars->path(jid_);
        if (path == avatar_)
            return;
        avatar_ = path;
        Q_EMIT avatarChanged();
    });

    WaClient *client = session_->client();
    connect(client, &WaClient::chatChanged, this, &ChatInfoView::onChat);
    // ui1: чат LID слит в номер - не «удалён», а тот же человек под номером.
    connect(client, &WaClient::chatMerged, this, [this](const QString &jid, const QString &into) {
        if (jid != jid_ || gone_)
            return;
        gone_ = true;
        Q_EMIT reopenAs(into);
    });
    connect(client, &WaClient::chatDeleted, this, [this](const QString &jid) {
        if (jid == jid_)
            markDeleted();
    });
    // ui2: связь появилась, пока страница открыта, - свежие «сведения».
    connect(client, &WaClient::stateChanged, this, [this](const QString &) { loadAbout(); });

    ChatInfoView *self = this;
    client->getChat(jid_, this, [self](const Reply &r) {
        const QJsonObject chat = r.ok ? r.object() : QJsonObject();
        if (!chat.isEmpty())
            self->applyChat(chat);
        else
            self->setTitle(text::Names::get(self->jid_));
        // Карточка - после названия: «~имя из профиля» показывается, только
        // если оно отличается от названия.
        if (self->group_)
            self->loadGroup();
        else
            self->loadContact();
    });
    loadAvatar();
}

QString ChatInfoView::initials() const
{
    return text::initials(title_);
}

QString ChatInfoView::muteText() const
{
    // Как в C#: «со звуком» - только когда отметки нет вовсе.
    return mutedUntil_ != 0 ? QStringLiteral("включить звук") : QStringLiteral("без звука на 8 часов");
}

QString ChatInfoView::archiveText() const
{
    return archived_ ? QStringLiteral("вернуть из архива") : QStringLiteral("в архив");
}

quint32 ChatInfoView::avatarColor() const
{
    return paletteFor(jid_);
}

// ----- загрузка -----

void ChatInfoView::applyChat(const QJsonObject &chat)
{
    const QString title = json::str(chat, "title");
    setTitle(title.isEmpty() ? text::Names::get(jid_) : title);
    const qint64 muted = json::num(chat, "mutedUntil");
    const bool archived = json::flag(chat, "archived");
    if (muted != mutedUntil_ || archived != archived_) {
        mutedUntil_ = muted;
        archived_ = archived;
        Q_EMIT chatStateChanged();
    }
}

void ChatInfoView::onChat(const QJsonObject &chat)
{
    if (json::str(chat, "jid") == jid_)
        applyChat(chat);
}

void ChatInfoView::loadContact()
{
    ChatInfoView *self = this;
    session_->client()->getContact(jid_, this, [self](const Reply &r) {
        if (!r.ok) {
            Log::write(QStringLiteral("chat"), QStringLiteral("карточка контакта: ") + r.error);
        } else {
            const QJsonObject c = r.object();
            const QString notify = json::str(c, "notify");
            self->notifyLine_ = !notify.isEmpty() && notify != self->title_ ? QLatin1Char('~') + notify : QString();
            const QString business = json::str(c, "verifiedName");
            self->businessLine_ = business.isEmpty() ? QString() : QStringLiteral("Бизнес: ") + business;
            // ui2: сохранённое - пока не пришло свежее с WhatsApp.
            if (!self->aboutFresh_)
                self->status_ = json::str(c, "status");
            self->composeAbout();
            // ui2: общие группы (ядро: участник - по номеру или по его LID).
            self->setCommonGroups(json::arr(c, "groups"));
        }
        // ui2 (Sup fetchProfile): «сведения» - свежие, с датой.
        self->loadAbout();
    });
}

// ----- ui2: «сведения» с WhatsApp, общие группы, большая картинка -----

void ChatInfoView::loadAbout()
{
    // Только человек и только при связи: ядро без неё отвечает ошибкой.
    if (group_ || aboutAsked_ || gone_ || !session_->client()->isOpen())
        return;
    aboutAsked_ = true;
    ChatInfoView *self = this;
    session_->client()->getAbout(jid_, this, [self](const Reply &r) {
        if (!r.ok) {
            // Не ответили (408) или связь пропала: спросим, когда она снова будет.
            self->aboutAsked_ = false;
            Log::write(QStringLiteral("chat"), QStringLiteral("сведения с WhatsApp: ") + r.error);
            return;
        }
        const QJsonObject a = r.object();
        self->aboutFresh_ = true;
        // Пусто - сведений нет или они скрыты: сохранённое не показываем.
        self->status_ = json::str(a, "about");
        const qint64 setAt = json::num(a, "setAt");
        self->aboutDate_ = setAt > 0 && !self->status_.isEmpty()
            ? QStringLiteral("изменено ") + text::longDate(text::fromUnix(setAt).date()) : QString();
        self->composeAbout();
    });
}

void ChatInfoView::composeAbout()
{
    QStringList lines;
    if (!notifyLine_.isEmpty())
        lines.append(notifyLine_);
    if (!businessLine_.isEmpty())
        lines.append(businessLine_);
    if (!status_.isEmpty())
        lines.append(status_);
    // Тот же текст - всё равно сигнал: дата могла смениться.
    hasAbout_ = !lines.isEmpty();
    about_ = lines.join(QLatin1Char('\n'));
    Q_EMIT aboutChanged();
}

void ChatInfoView::setCommonGroups(const QJsonArray &groups)
{
    QVector<MemberRow> rows;
    for (int i = 0; i < groups.size(); ++i) {
        const QJsonObject g = groups.at(i).toObject();
        MemberRow row;
        row.jid = json::str(g, "jid");
        if (row.jid.isEmpty())
            continue;
        const QString title = json::str(g, "title");
        row.name = title.isEmpty() ? session_->chatTitle(row.jid) : title;
        rows.append(row);
    }
    commonGroups_->setRows(rows);
    const QString header = rows.isEmpty() ? QString()
        : QStringLiteral("общие группы (") + QString::number(rows.size()) + QLatin1Char(')');
    if (header == commonGroupsHeader_)
        return;
    commonGroupsHeader_ = header;
    Q_EMIT commonGroupsChanged();
}

QString ChatInfoView::groupChat(int row) const
{
    return commonGroups_->jidAt(row);
}

QString ChatInfoView::callNumberOf(const QString &jid)
{
    // Только номер человека: у группы и у LID (цифры не номер) звонить некуда.
    if (!jid.endsWith(QLatin1String("@s.whatsapp.net")))
        return QString();
    QString user = jid.left(jid.indexOf(QLatin1Char('@')));
    const int colon = user.indexOf(QLatin1Char(':'));
    if (colon >= 0)
        user = user.left(colon);
    for (int i = 0; i < user.size(); ++i) {
        if (!user.at(i).isDigit())
            return QString();
    }
    return user.isEmpty() ? QString() : QLatin1Char('+') + user;
}

void ChatInfoView::setCanCall(bool on)
{
    if (on == canCall_)
        return;
    const bool before = callable();
    canCall_ = on;
    if (before != callable())
        Q_EMIT callableChanged();
}

void ChatInfoView::showFull(const QString &path)
{
    fullAvatar_ = true;
    // ui2: ядро держит большую в одном файле. Перекачана с прошлого показа
    // (пока страница открыта или между открытиями) - кэш загрузчика уже без
    // прежней картинки (AvatarCache::showFull), путь - заново, чтобы Pic
    // разобрал файл снова.
    const bool stale = session_->avatars()->showFull(jid_, path);
    if (path == avatar_) {
        if (!stale)
            return;
        avatar_.clear();
        Q_EMIT avatarChanged();
    }
    avatar_ = path;
    Q_EMIT avatarChanged();
}

void ChatInfoView::dropFull()
{
    // ui2 (Sup fetchProfile: gone - photo.clear()): ответ без картинки -
    // её убрали или скрыли от нас, ядро стёрло файл. Показанная из
    // сохранённой - прочь (и из кэша загрузчика), иначе на странице висела бы
    // убранная фотография, а нажатие открывало бы стёртый файл; вместо неё -
    // маленькая из кэша аватарок или буквы.
    session_->avatars()->forgetFull(jid_);
    if (!fullAvatar_)
        return;
    fullAvatar_ = false;
    avatar_ = session_->avatars()->path(jid_);
    Q_EMIT avatarChanged();
}

void ChatInfoView::loadGroup()
{
    ChatInfoView *self = this;
    session_->client()->getGroup(jid_, this, [self](const Reply &r) {
        if (!r.ok) {
            self->setAbout(false, QStringLiteral("Сведения о группе не получить: ") + r.error);
            return;
        }
        const QJsonObject g = r.object();
        if (g.isEmpty())
            return;
        const QString desc = json::str(g, "desc");
        if (!desc.isEmpty())
            self->setAbout(true, desc);
        if (json::has(g, "creation"))
            self->setPhoneText(QStringLiteral("группа, создана ")
                               + text::longDate(text::fromUnix(json::num(g, "creation")).date()));

        QVector<MemberRow> rows;
        const QJsonArray participants = json::arr(g, "participants");
        const QJsonObject me = self->session_->client()->me();
        const QString meJid = json::str(me, "jid");
        const QString meLid = json::str(me, "lid");
        for (int i = 0; i < participants.size(); ++i) {
            const QJsonObject p = participants.at(i).toObject();
            MemberRow m;
            m.jid = json::str(p, "jid");
            const QString admin = json::str(p, "admin");
            m.role = admin == QLatin1String("superadmin") ? QStringLiteral("владелец")
                   : admin == QLatin1String("admin") ? QStringLiteral("админ") : QString();
            text::Names::remember(m.jid, json::str(p, "name"));
            // ui1: ядро называет человека без имени цифрами (у LID - цифрами
            // LID): это не имя. Номер - только настоящий (не LID).
            const QString name = json::str(p, "name");
            const QString number = text::shownNumber(m.jid);
            const bool itsMe = (!meJid.isEmpty() && m.jid == meJid) || (!meLid.isEmpty() && m.jid == meLid);
            if (itsMe) {
                m.name = QStringLiteral("Вы");
                m.detail = number;
            } else if (!name.isEmpty() && !text::Names::looksLikeNumber(name, m.jid)) {
                m.name = name;
                m.detail = number;
            } else {
                m.name = number.isEmpty() ? unnamedText() : number;
                m.detail = QString();
            }
            rows.append(m);
        }
        sortMembers(&rows, meJid, meLid);
        self->members_->setRows(rows);
        self->membersHeader_ = QStringLiteral("участники (") + QString::number(rows.size()) + QLatin1Char(')');
        Q_EMIT self->membersHeaderChanged();
    });
}

void ChatInfoView::loadAvatar()
{
    ChatInfoView *self = this;
    WaClient *client = session_->client();
    // ui2 (Sup fetchProfile): сохранённая большая - сразу, без сети (её уже
    // можно открыть на весь экран), пока обычный запрос спрашивает свежую.
    client->cachedProfilePicture(jid_, true, this, [self](const Reply &r) {
        const QString path = r.ok ? r.text() : QString();
        if (path.isEmpty() || self->freshAvatar_)
            return;     // нет сохранённой или свежая уже пришла
        self->showFull(path);
    });
    client->profilePicture(jid_, true, this, [self](const Reply &r) {
        // Нет сети или сервер не ответил - что показано, то и остаётся
        // (ui1: маленькая картинка или буквы; ui2: или сохранённая большая -
        // ядро и само отдаёт её без связи и при 408).
        if (!r.ok)
            return;
        self->freshAvatar_ = true;
        const QString path = r.text();
        if (path.isEmpty())
            self->dropFull();      // ui2: картинки нет или она скрыта
        else
            self->showFull(path);  // тот же файл, перекачан - путь заново
    });
}

// ----- ui1: участники -----

QString ChatInfoView::memberChat(int row) const
{
    if (row < 0 || row >= members_->count())
        return QString();
    const MemberRow &m = members_->at(row);
    const QJsonObject me = session_->client()->me();
    if (m.jid == json::str(me, "jid") || m.jid == json::str(me, "lid"))
        return QString();   // это мы
    return m.jid;
}

namespace {

// Порядок участников (Sup groupInfo: ORDER BY role DESC, имя IS NULL, имя).
int roleRank(const QString &role)
{
    if (role == QStringLiteral("владелец"))
        return 0;
    if (role == QStringLiteral("админ"))
        return 1;
    return 2;
}

struct MemberLess {
    QString me;
    QString meLid;

    bool isMe(const MemberRow &r) const
    {
        return (!me.isEmpty() && r.jid == me) || (!meLid.isEmpty() && r.jid == meLid);
    }
    static bool unnamed(const MemberRow &r)
    {
        return text::Names::looksLikeNumber(r.name, r.jid) || r.name == unnamedText();
    }
    bool operator()(const MemberRow &a, const MemberRow &b) const
    {
        if (isMe(a) != isMe(b))
            return isMe(a);
        const int ra = roleRank(a.role);
        const int rb = roleRank(b.role);
        if (ra != rb)
            return ra < rb;
        // Названные - раньше тех, у кого только номер (имя - сам номер).
        const bool na = unnamed(a);
        const bool nb = unnamed(b);
        if (na != nb)
            return !na;
        return QString::localeAwareCompare(a.name, b.name) < 0;
    }
};

} // namespace

void ChatInfoView::sortMembers(QVector<MemberRow> *rows, const QString &me, const QString &meLid)
{
    MemberLess less;
    less.me = me;
    less.meLid = meLid;
    std::stable_sort(rows->begin(), rows->end(), less);
}

// ----- действия -----

void ChatInfoView::modify(const QString &key, const QJsonValue &value, const std::function<void ()> &done)
{
    QJsonObject request;
    request.insert(QStringLiteral("chat"), jid_);
    request.insert(key, value);
    ChatInfoView *self = this;
    session_->client()->modifyChat(request, this, [self, key, done](const Reply &r) {
        if (!r.ok) {
            Log::fail(QStringLiteral("chat"), QStringLiteral("сведения: ") + key, r.error);
            Q_EMIT self->alert(QStringLiteral("Не вышло"), r.error.isEmpty() ? key : r.error);
            return;
        }
        if (done)
            done();
    });
}

void ChatInfoView::toggleMute()
{
    const qint64 until = mutedUntil_ != 0
        ? 0 : QDateTime::currentMSecsSinceEpoch() + qint64(kMuteHours) * 3600 * 1000;
    ChatInfoView *self = this;
    modify(QStringLiteral("muteUntilMs"), double(until), [self, until]() {
        // Событие "chat" ядра придёт следом и скажет то же самое.
        if (self->mutedUntil_ == until)
            return;
        self->mutedUntil_ = until;
        Q_EMIT self->chatStateChanged();
    });
}

void ChatInfoView::toggleArchive()
{
    const bool archived = !archived_;
    ChatInfoView *self = this;
    modify(QStringLiteral("archive"), archived, [self, archived]() {
        if (self->archived_ == archived)
            return;
        self->archived_ = archived;
        Q_EMIT self->chatStateChanged();
    });
}

void ChatInfoView::clearHistory()
{
    modify(QStringLiteral("clear"), true, std::function<void ()>());
}

void ChatInfoView::deleteChat()
{
    // Ядро шлёт chat_delete сразу - deleted() придёт из него; здесь - на
    // случай, если событие разминётся с ответом.
    ChatInfoView *self = this;
    modify(QStringLiteral("delete"), true, [self]() { self->markDeleted(); });
}

void ChatInfoView::markDeleted()
{
    if (gone_)
        return;
    gone_ = true;
    Q_EMIT deleted();
}

// ----- состояние для показа -----

void ChatInfoView::setTitle(const QString &value)
{
    if (value == title_)
        return;
    title_ = value;
    Q_EMIT titleChanged();
}

void ChatInfoView::setAbout(bool header, const QString &text)
{
    if (header == hasAbout_ && text == about_)
        return;
    hasAbout_ = header;
    about_ = text;
    Q_EMIT aboutChanged();
}

void ChatInfoView::setPhoneText(const QString &value)
{
    if (value == phoneText_)
        return;
    phoneText_ = value;
    Q_EMIT phoneTextChanged();
}

} // namespace wa
