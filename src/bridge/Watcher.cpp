#include "pch.h"
#include "Watcher.h"

#include <QtCore/QMetaMethod>
#include <QtCore/QMetaProperty>
#include <QtCore/QThread>

using namespace qx::detail;

namespace {

// A watcher dies together with its target when both live on the same thread.
QObject *ownerFor(QObject *target)
{
    return target->thread() == QThread::currentThread() ? target : nullptr;
}

} // namespace

PropertyWatcher::PropertyWatcher(QObject *target, const Callback &callback)
    : QObject(ownerFor(target)), m_callback(std::make_shared<const Callback>(callback)),
      m_target(target)
{
    if (!parent())
        QObject::connect(target, &QObject::destroyed, this, &QObject::deleteLater);
}

void PropertyWatcher::watch(int propertyIndex)
{
    QObject *target = m_target.data();
    if (!target || propertyIndex < 0)
        return;

    const QMetaProperty property = target->metaObject()->property(propertyIndex);
    if (!property.hasNotifySignal())
        return;
    const int signalIndex = property.notifySignalIndex();

    bool signalConnected = false;
    for (size_t i = 0; i < m_subscriptions.size(); ++i) {
        if (m_subscriptions[i].propertyIndex == propertyIndex)
            return;
        if (m_subscriptions[i].signalIndex == signalIndex)
            signalConnected = true;
    }

    if (!signalConnected) {
        // Our own meta-object never changes, so the slot is looked up once.
        static const int slotIndex = staticMetaObject.indexOfSlot("onNotify()");
        QObject::connect(target, property.notifySignal(), this, staticMetaObject.method(slotIndex));
    }

    const Subscription subscription = { signalIndex, propertyIndex };
    m_subscriptions.push_back(subscription);
}

void PropertyWatcher::onNotify()
{
    const int signalIndex = senderSignalIndex();

    // The common shape is one property per NOTIFY signal. There is then nothing to
    // iterate and no way back into this object after the callback, so the liveness
    // guard the multi-property case needs is skipped: a QPointer to a QObject takes
    // the shared reference-count path, which is the most expensive thing on this
    // path. The callback itself is kept alive by a local reference because it may
    // delete the watcher, and with it the std::function.
    int first = -1;
    int count = 0;
    for (size_t i = 0; i < m_subscriptions.size(); ++i) {
        if (m_subscriptions[i].signalIndex != signalIndex)
            continue;
        if (count == 0)
            first = m_subscriptions[i].propertyIndex;
        ++count;
    }
    if (count == 0)
        return;

    const std::shared_ptr<const Callback> callback = m_callback;
    if (count == 1) {
        (*callback)(first);
        return;
    }

    // Several properties share this signal: stop the moment the watcher is gone.
    const QPointer<PropertyWatcher> alive(this);
    for (size_t i = 0; i < m_subscriptions.size(); ++i) {
        if (m_subscriptions[i].signalIndex != signalIndex)
            continue;
        (*callback)(m_subscriptions[i].propertyIndex);
        if (!alive)
            return;
    }
}
