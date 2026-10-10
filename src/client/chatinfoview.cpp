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
{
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
            return;
        }
        const QJsonObject c = r.object();
        if (c.isEmpty())
            return;
        QStringList lines;
        const QString notify = json::str(c, "notify");
        if (!notify.isEmpty() && notify != self->title_)
            lines.append(QLatin1Char('~') + notify);
        const QString business = json::str(c, "verifiedName");
        if (!business.isEmpty())
            lines.append(QStringLiteral("Бизнес: ") + business);
        const QString status = json::str(c, "status");
        if (!status.isEmpty())
            lines.append(status);
        if (!lines.isEmpty())
            self->setAbout(true, lines.join(QLatin1Char('\n')));
    });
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
    session_->client()->profilePicture(jid_, true, this, [self](const Reply &r) {
        // Скрыта или нет сети - остаются буквы (ui1: или маленькая картинка).
        const QString path = r.ok ? r.text() : QString();
        if (path.isEmpty())
            return;
        self->fullAvatar_ = true;
        if (path == self->avatar_)
            return;
        self->avatar_ = path;
        Q_EMIT self->avatarChanged();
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
