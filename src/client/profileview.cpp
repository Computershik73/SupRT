#include "pch_qt.h"
#include "profileview.h"

#include <QtCore/QFile>
#include <QtCore/QPointer>

#include "avatarcache.h"
#include "session.h"
#include "json/jsonread.h"
#include "log/log.h"
#include "text/formats.h"
#include "wa/waclient.h"

namespace wa {

ProfileView::ProfileView(WaSession *session, QObject *parent)
    : QObject(parent)
    , session_(session)
    , aboutSetAt_(0)
    , aboutAsked_(false)
    , aboutFresh_(false)
    , freshPhoto_(false)
    , photoGeneration_(0)
    , pending_(0)
{
    WaClient *client = session_->client();
    connect(session_, &WaSession::meChanged, this, &ProfileView::onMe);
    // Связь появилась, пока страница открыта, - свежие «сведения».
    connect(client, &WaClient::stateChanged, this, [this](const QString &) { loadAbout(); });
    // Своё фото сменилось (наше «изменить» или с телефона): перечитать.
    connect(client, &WaClient::avatarChanged, this, [this](const QString &jid) {
        if (!jid_.isEmpty() && jid == jid_)
            reloadPhoto();
    });

    onMe();
    // Своей учётной записи ещё нет (соединение не открывалось с запуска):
    // ядро знает её из сохранённого входа - придёт meChanged.
    if (client->me().isEmpty() && client->isCreated())
        client->refreshMe(this, ReplyHandler());
}

// ----- что показывается -----

QString ProfileView::title() const
{
    return savedName_.isEmpty() ? phone_ : savedName_;
}

QString ProfileView::initials() const
{
    return text::initials(title());
}

QString ProfileView::aboutLeft() const
{
    return QStringLiteral("осталось ") + QString::number(qMax(0, int(kAboutMax) - about_.size()));
}

QString ProfileView::aboutDate() const
{
    if (aboutSetAt_ <= 0 || savedAbout_.isEmpty())
        return QString();
    return QStringLiteral("изменено ") + text::longDate(text::fromUnix(aboutSetAt_).date());
}

QString ProfileView::outgoing(const QString &draft, int max)
{
    // Без пробелов по краям и не длиннее max - по границе знака: половина
    // суррогатной пары (смайл) ушла бы в WhatsApp знаком «?».
    QString text = draft.trimmed();
    if (text.size() > max) {
        int cut = max;
        if (cut > 0 && text.at(cut - 1).isHighSurrogate())
            --cut;
        text = text.left(cut).trimmed();
    }
    return text;
}

bool ProfileView::nameEdited() const
{
    // Поле сравнивается с тем, что в нём показали, как есть: нетронутое имя
    // с пробелом на конце или длиннее 25 (так его задали на телефоне) - не
    // изменение: оно не уходит и не режется.
    return name_ != savedName_ && outgoing(name_, kNameMax) != savedName_;
}

bool ProfileView::aboutEdited() const
{
    return about_ != savedAbout_ && outgoing(about_, kAboutMax) != savedAbout_;
}

bool ProfileView::canSave() const
{
    if (busy() || jid_.isEmpty())
        return false;
    const bool name = nameEdited();
    if (name && outgoing(name_, kNameMax).isEmpty())
        return false;   // WhatsApp не даёт пустого имени
    return name || aboutEdited();
}

void ProfileView::setName(const QString &value)
{
    // Как введено: обратная запись другого значения сдвинула бы каретку.
    if (value == name_)
        return;
    name_ = value;
    Q_EMIT nameChanged();
    Q_EMIT canSaveChanged();
}

void ProfileView::setAbout(const QString &value)
{
    if (value == about_)
        return;
    about_ = value;
    Q_EMIT aboutChanged();
    Q_EMIT canSaveChanged();
}

// ----- загрузка -----

void ProfileView::onMe()
{
    const QJsonObject me = session_->client()->me();
    const QString jid = json::str(me, "jid");
    const QString name = json::str(me, "name");
    const bool newAccount = jid != jid_;
    // Поле, которого не трогали (в нём то, что показали), - за свежим именем.
    const bool untouched = name_ == savedName_;
    jid_ = jid;
    phone_ = jid.isEmpty() ? QString() : text::phone(jid);
    savedName_ = name;
    if (untouched && name_ != name) {
        name_ = name;
        Q_EMIT nameChanged();
    }
    Q_EMIT profileChanged();
    Q_EMIT canSaveChanged();
    if (!newAccount || jid_.isEmpty())
        return;

    // Своя карточка: сохранённые «сведения» - сразу.
    ProfileView *self = this;
    const QString forJid = jid_;
    session_->client()->getContact(jid_, this, [self, forJid](const Reply &r) {
        if (!r.ok || forJid != self->jid_ || self->aboutFresh_)
            return;
        self->setSavedAbout(json::str(r.object(), "status"), self->aboutSetAt_);
    });
    loadAbout();
    loadPhoto();
}

void ProfileView::setSavedAbout(const QString &text, qint64 setAt)
{
    const bool untouched = about_ == savedAbout_;
    const QString before = aboutDate();
    savedAbout_ = text;
    aboutSetAt_ = setAt;
    if (untouched && about_ != text) {
        about_ = text;
        Q_EMIT aboutChanged();
    }
    if (before != aboutDate())
        Q_EMIT aboutDateChanged();
    Q_EMIT canSaveChanged();
}

void ProfileView::loadAbout()
{
    // Свои «сведения» с WhatsApp (usync status, как у собеседника): только при связи.
    if (jid_.isEmpty() || aboutAsked_ || !session_->client()->isOpen())
        return;
    aboutAsked_ = true;
    ProfileView *self = this;
    const QString forJid = jid_;
    session_->client()->getAbout(jid_, this, [self, forJid](const Reply &r) {
        if (forJid != self->jid_)
            return;
        if (!r.ok) {
            self->aboutAsked_ = false;     // спросим снова, когда будет связь
            Log::write(QStringLiteral("app"), QStringLiteral("свои сведения с WhatsApp: ") + r.error);
            return;
        }
        const QJsonObject a = r.object();
        self->aboutFresh_ = true;
        self->setSavedAbout(json::str(a, "about"), json::num(a, "setAt"));
    });
}

void ProfileView::loadPhoto()
{
    const int generation = ++photoGeneration_;
    freshPhoto_ = false;
    ProfileView *self = this;
    WaClient *client = session_->client();
    // Сохранённое - сразу, без сети; свежее - обычным запросом.
    client->cachedProfilePicture(jid_, true, this, [self, generation](const Reply &r) {
        const QString path = r.ok ? r.text() : QString();
        if (generation != self->photoGeneration_ || self->freshPhoto_ || path.isEmpty())
            return;
        self->showPhoto(path);
    });
    client->profilePicture(jid_, true, this, [self, generation](const Reply &r) {
        if (generation != self->photoGeneration_)
            return;
        const QString path = r.ok ? r.text() : QString();
        if (!r.ok) {
            // Нет связи (и сохранённого нет): что показано, то и остаётся.
            Log::write(QStringLiteral("app"), QStringLiteral("своё фото: ") + r.error);
            return;
        }
        self->freshPhoto_ = true;
        if (path.isEmpty()) {
            // Фото нет (убрали здесь или на телефоне; ядро стёрло файл):
            // буквы, прежняя картинка - и из кэша загрузчика.
            self->session_->avatars()->forgetFull(self->jid_);
            if (!self->photo_.isEmpty()) {
                self->photo_.clear();
                Q_EMIT self->photoChanged();
            }
            return;
        }
        // Тот же файл, перекачан, - showPhoto поставит путь заново.
        self->showPhoto(path);
    });
}

void ProfileView::reloadPhoto()
{
    // Ядро уже удалило прежние файлы фото: прежнюю картинку - из кэша
    // загрузчика (новая ляжет в тот же файл), на фото пока буквы.
    if (jid_.isEmpty())
        return;
    session_->avatars()->forgetFull(jid_);
    if (!photo_.isEmpty()) {
        photo_.clear();
        Q_EMIT photoChanged();
    }
    loadPhoto();
}

void ProfileView::showPhoto(const QString &path)
{
    // Ядро держит фото в одном файле: перекачан с прошлого показа (здесь или
    // на прошлом открытии страницы) - кэш загрузчика уже без прежней
    // картинки (AvatarCache::showFull), путь - заново, чтобы Pic разобрал
    // файл снова.
    const bool stale = session_->avatars()->showFull(jid_, path);
    if (path == photo_) {
        if (!stale)
            return;
        photo_.clear();
        Q_EMIT photoChanged();
    }
    photo_ = path;
    Q_EMIT photoChanged();
}

// ----- изменения: только по действию человека -----

void ProfileView::begin(const QString &what)
{
    busyText_ = what;
    ++pending_;
    Q_EMIT busyChanged();
    Q_EMIT canSaveChanged();
}

void ProfileView::end()
{
    if (pending_ > 0)
        --pending_;
    Q_EMIT busyChanged();
    Q_EMIT canSaveChanged();
}

void ProfileView::fail(const QString &title, const Reply &r)
{
    Log::fail(QStringLiteral("app"), title, r.error);
    Q_EMIT alert(title, r.notConnected() ? QStringLiteral("Нет соединения с WhatsApp.") : r.error);
}

void ProfileView::update(const QJsonObject &request, const QString &what, const QString &failure,
                         const std::function<void ()> &done, const std::function<void ()> &cleanup)
{
    begin(what);
    // Получатель ответа - сам клиент (ctx пуст): страница может уйти, пока
    // фото выгружается, а копию в папке исходящих убрать и неудачу сказать
    // надо всё равно.
    QPointer<ProfileView> guard(this);
    WaSession *session = session_;
    session_->client()->updateProfile(request, nullptr, [guard, session, failure, done, cleanup](const Reply &r) {
        if (cleanup)
            cleanup();
        if (!guard) {
            if (!r.ok) {
                Log::fail(QStringLiteral("app"), failure, r.error);
                session->showFailure(failure, r.notConnected() ? QStringLiteral("Нет соединения с WhatsApp.") : r.error);
            }
            return;
        }
        guard->end();
        if (!r.ok) {
            guard->fail(failure, r);
            return;
        }
        if (done)
            done();
    });
}

void ProfileView::save()
{
    if (!canSave())
        return;
    // Только то, что человек изменил (nameEdited, aboutEdited): нетронутое
    // поле не уходит - и не режется.
    const bool sendName = nameEdited();
    const bool sendAbout = aboutEdited();
    const QString name = outgoing(name_, kNameMax);
    const QString about = outgoing(about_, kAboutMax);
    ProfileView *self = this;
    if (sendName) {
        QJsonObject q;
        q.insert(QStringLiteral("name"), name);
        update(q, QStringLiteral("сохранение…"), QStringLiteral("Имя не сохранилось"), [self, name]() {
            // Событие me с новым именем ядро шлёт само; до него - то, что ушло.
            // Черновик с тех пор не меняли - в поле ушедшее, как есть.
            const bool same = outgoing(self->name_, kNameMax) == name;
            self->savedName_ = name;
            if (same && self->name_ != name) {
                self->name_ = name;
                Q_EMIT self->nameChanged();
            }
            Q_EMIT self->profileChanged();
            Q_EMIT self->canSaveChanged();
        }, std::function<void ()>());
    }
    if (sendAbout) {
        QJsonObject q;
        q.insert(QStringLiteral("about"), about);
        update(q, QStringLiteral("сохранение…"), QStringLiteral("Сведения не сохранились"), [self, about]() {
            const bool same = outgoing(self->about_, kAboutMax) == about;
            self->aboutFresh_ = true;
            self->setSavedAbout(about, QDateTime::currentMSecsSinceEpoch() / 1000);
            if (same && self->about_ != about) {
                self->about_ = about;
                Q_EMIT self->aboutChanged();
                Q_EMIT self->canSaveChanged();
            }
        }, std::function<void ()>());
    }
}

void ProfileView::setPhoto(const QString &path)
{
    if (path.isEmpty())
        return;
    if (jid_.isEmpty()) {
        QFile::remove(path);
        return;
    }
    QJsonObject q;
    q.insert(QStringLiteral("photo"), path);
    ProfileView *self = this;
    update(q, QStringLiteral("фото загружается…"), QStringLiteral("Фото не сменилось"), [self]() {
        // Событие avatar придёт и само; перечитать сразу не помешает.
        self->reloadPhoto();
    }, [path]() {
        // Ядро прочло файл внутри вызова: копия больше не нужна.
        QFile::remove(path);
    });
}

void ProfileView::removePhoto()
{
    if (jid_.isEmpty())
        return;
    QJsonObject q;
    q.insert(QStringLiteral("removePhoto"), true);
    ProfileView *self = this;
    update(q, QStringLiteral("фото удаляется…"), QStringLiteral("Фото не удалилось"), [self]() {
        self->session_->avatars()->forgetFull(self->jid_);
        ++self->photoGeneration_;   // запоздалый ответ прежнего чтения - не в счёт
        if (!self->photo_.isEmpty()) {
            self->photo_.clear();
            Q_EMIT self->photoChanged();
        }
    }, std::function<void ()>());
}

} // namespace wa
