#include "pch_qt.h"
#include "avatarcache.h"

#include <QtCore/QFileInfo>
#include <QtCore/QTimer>

#include "wa/waclient.h"

namespace wa {

AvatarCache::AvatarCache(WaClient *client, QObject *parent)
    : QObject(parent)
    , client_(client)
    , inFlight_(0)
    , scheduled_(false)
{
}

QString AvatarCache::path(const QString &jid)
{
    if (jid.isEmpty())
        return QString();
    QHash<QString, Entry>::iterator it = entries_.find(jid);
    if (it != entries_.end())
        return it->state == Known ? it->path : QString();
    entries_.insert(jid, Entry());
    queue_.append(jid);
    schedule();
    return QString();
}

QString AvatarCache::known(const QString &jid) const
{
    const QHash<QString, Entry>::const_iterator it = entries_.constFind(jid);
    return it != entries_.constEnd() && it->state == Known ? it->path : QString();
}

void AvatarCache::dropQueued(const QStringList &jids)
{
    for (int i = 0; i < jids.size(); ++i) {
        QHash<QString, Entry>::iterator it = entries_.find(jids.at(i));
        if (it == entries_.end() || it->state != Queued)
            continue;   // идущий запрос доходит (его ответ запомнится)
        entries_.erase(it);
        queue_.removeAll(jids.at(i));
    }
}

void AvatarCache::forget(const QString &jid)
{
    // ui2: большая - тоже (ядро стёрло её файл вместе с маленькой), и когда
    // маленькой здесь нет вовсе.
    forgetFull(jid);
    QHash<QString, Entry>::iterator it = entries_.find(jid);
    if (it == entries_.end())
        return;
    if (it->state == Queued || it->state == Fetching)
        return;     // и так спросится заново
    const QString old = it->path;
    entries_.erase(it);
    if (!old.isEmpty())
        Q_EMIT forgotten(old);
    Q_EMIT changed(jid);
}

bool AvatarCache::showFull(const QString &jid, const QString &path)
{
    if (jid.isEmpty() || path.isEmpty())
        return false;
    const QDateTime stamp = QFileInfo(path).lastModified();
    Full &shown = full_[jid];
    const bool stale = shown.path == path && shown.stamp != stamp;
    shown.path = path;
    shown.stamp = stamp;
    if (stale)
        Q_EMIT forgotten(path);
    return stale;
}

void AvatarCache::forgetFull(const QString &jid)
{
    const QHash<QString, Full>::iterator it = full_.find(jid);
    if (it == full_.end())
        return;
    const QString path = it->path;
    full_.erase(it);
    Q_EMIT forgotten(path);
}

void AvatarCache::retryFailed()
{
    QStringList failed;
    for (QHash<QString, Entry>::const_iterator it = entries_.constBegin(); it != entries_.constEnd(); ++it) {
        if (it->state == Failed)
            failed.append(it.key());
    }
    for (int i = 0; i < failed.size(); ++i) {
        entries_.remove(failed[i]);
        Q_EMIT changed(failed[i]);
    }
}

void AvatarCache::schedule()
{
    if (scheduled_)
        return;
    scheduled_ = true;
    QTimer::singleShot(0, this, &AvatarCache::pump);
}

void AvatarCache::pump()
{
    scheduled_ = false;
    while (inFlight_ < int(kMaxInFlight) && !queue_.isEmpty()) {
        const QString jid = queue_.takeLast();
        QHash<QString, Entry>::iterator it = entries_.find(jid);
        if (it == entries_.end() || it->state != Queued)
            continue;
        it->state = Fetching;
        ++inFlight_;
        AvatarCache *self = this;
        client_->profilePicture(jid, false, this, [self, jid](const Reply &r) {
            --self->inFlight_;
            QHash<QString, Entry>::iterator e = self->entries_.find(jid);
            if (e != self->entries_.end()) {
                if (r.ok && !r.text().isEmpty()) {
                    e->state = Known;
                    e->path = r.text();
                } else {
                    // Не в сети, скрыта, запрос не прошёл - останется силуэт.
                    // Пустой ответ ядра значит и «нет аватарки», и «нет
                    // связи, а файла ещё нет»: спросить снова при открытии
                    // соединения (повтор у ядра дешёвый - отметка .none).
                    e->state = Failed;
                }
                if (!e->path.isEmpty())
                    Q_EMIT self->changed(jid);
            }
            self->schedule();
        });
    }
}

} // namespace wa
