#pragma once

// Pure Qt header (processed by moc): keep C++/CX syntax out of it.

#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <functional>
#include <memory>
#include <vector>

namespace qx { namespace detail {

// Subscribes to the NOTIFY signals of a QObject and reports which properties
// changed.
//
// Subscription is per property and on demand: watch() is called when XAML resolves
// a binding to that property, so a backend with twenty properties of which six are
// bound makes six connections and the other fourteen never raise anything across
// the boundary. Connecting to everything up front also meant paying a full XAML
// event raise, and XAML's own name dispatch, for every change nothing was bound to.
class PropertyWatcher : public QObject
{
    Q_OBJECT
public:
    typedef std::function<void(int propertyIndex)> Callback;
    PropertyWatcher(QObject *target, const Callback &callback);

    // Idempotent; does nothing for a property without a NOTIFY signal.
    void watch(int propertyIndex);

private Q_SLOTS:
    void onNotify();

private:
    struct Subscription
    {
        int signalIndex;
        int propertyIndex;
    };

    std::shared_ptr<const Callback> m_callback;
    QPointer<QObject> m_target;
    // One entry per watched property. Several properties can share one NOTIFY
    // signal, so signal indexes repeat and the signal itself is connected once.
    std::vector<Subscription> m_subscriptions;
};

} }
