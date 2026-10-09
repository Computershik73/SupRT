#include "pch.h"
#include "QtXaml.h"
#include "Proxies.h"

#include <QtCore/QAbstractEventDispatcher>
#include <QtCore/QAtomicPointer>
#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QElapsedTimer>
#include <QtCore/QEvent>
#include <QtCore/QPointer>
#include <QtCore/QThread>
#include <map>
#include <unordered_map>
#include <vector>

QT_BEGIN_NAMESPACE
Q_CORE_EXPORT uint qGlobalPostedEventsCount();
QT_END_NAMESPACE

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::UI::Core;

namespace {

class XamlEventDispatcher;
QAtomicPointer<XamlEventDispatcher> s_dispatcher;

enum RuntimeState
{
    NotStarted,
    Running,
    ShuttingDown,
    Finished
};
RuntimeState s_state = NotStarted;  // UI thread only
CoreDispatcher ^s_uiDispatcher;     // outlives the Qt dispatcher, for deferred shutdown
int s_deliveryDepth = 0;            // > 0 while the dispatcher is delivering Qt events

struct DeliveryScope
{
    DeliveryScope() { ++s_deliveryDepth; }
    ~DeliveryScope() { --s_deliveryDepth; }
};

void shutdown();

// Qt timers the dispatcher has to drive itself.
//
// A Qt timer of interval 0 means "fire on every pass of the event loop", which
// is not something a DispatcherTimer can express. Qt's own WinRT dispatcher
// solves it by posting a timer event to itself and reposting it after every
// delivery; this does the same, with its own event type carrying a serial.
//
// The serial is what makes id reuse safe. Qt hands out timer ids from a free
// list, so by the time a stale event is delivered its id may already belong to
// a different object's timer. Qt drops those through the private
// QCoreApplicationPrivate::removePostedTimerEvent(); matching a serial against
// the timer table achieves the same with public API only.
const QEvent::Type kZeroTimerEventType = QEvent::Type(QEvent::registerEventType());

class ZeroTimerEvent : public QEvent
{
public:
    ZeroTimerEvent(int id, quint64 serialNumber)
        : QEvent(kZeroTimerEventType), timerId(id), serial(serialNumber)
    {
    }

    const int timerId;
    const quint64 serial;
};

// Qt event dispatcher for the XAML UI thread.
//
// Posted events are delivered from a CoreDispatcher callback scheduled by
// wakeUp(); Qt timers are driven by DispatcherTimers. The XAML message loop is
// never blocked, so processEvents() never waits.
//
// Unlike Qt's QEventDispatcherWinRT this does not CoInitializeEx(): the XAML UI
// thread is already an ASTA, and initialising it again as a plain STA only
// returns RPC_E_CHANGED_MODE (which Qt ignores). Worker threads still get Qt's
// own dispatcher, which does initialise their apartment.
class XamlEventDispatcher : public QAbstractEventDispatcher
{
public:
    explicit XamlEventDispatcher(CoreDispatcher ^dispatcher)
        : m_dispatcher(dispatcher), m_scheduled(0), m_serial(0)
    {
        m_clock.start();
    }

    ~XamlEventDispatcher()
    {
        s_dispatcher.testAndSetOrdered(this, nullptr);
        // Pending RunAsync / Tick callbacks see a null s_dispatcher and do nothing.
        // DispatcherTimer may only be touched from its own thread.
        if (m_dispatcher->HasThreadAccess) {
            for (auto &entry : m_timers) {
                if (entry.second.timer)
                    entry.second.timer->Stop();
            }
        }
        m_timers.clear();
    }

    // The XAML thread cannot block, so WaitForMoreEvents is ignored: never run
    // QEventLoop::exec() / QCoreApplication::exec() on this thread.
    //
    // Timers are activated here as well as from their Tick, because this is also
    // what runs when something enters a nested event loop on the UI thread -
    // QCoreApplication::processEvents(), or Qt's own
    // QWinRTFunctions::await(op, ProcessMainThreadEvents) inside
    // QNativeSocketEngine::waitForWrite(). A DispatcherTimer cannot tick while
    // such a loop holds the thread, so without this every QTimer in the
    // application would stop for as long as the nested wait runs.
    bool processEvents(QEventLoop::ProcessEventsFlags) override
    {
        DeliveryScope scope;
        const bool hadEvents = qGlobalPostedEventsCount() > 0;
        QCoreApplication::sendPostedEvents();
        const bool firedTimers = activateTimers(StarvedOnly) > 0;
        Q_EMIT awake();
        return hadEvents || firedTimers;
    }

    bool hasPendingEvents() override
    {
        return qGlobalPostedEventsCount() > 0 || hasStarvedTimer();
    }

    void registerSocketNotifier(QSocketNotifier *) override
    {
        qWarning("QtXaml: socket notifiers are not supported on WinRT");
    }

    void unregisterSocketNotifier(QSocketNotifier *) override
    {
    }

    void registerTimer(int timerId, int interval, Qt::TimerType timerType, QObject *object) override
    {
        // The same preconditions Qt's own dispatchers enforce. Silently accepting
        // a timer from the wrong thread would park it in a table nothing reads.
        if (timerId < 1 || interval < 0 || !object) {
            qWarning("QtXaml: registerTimer: invalid arguments");
            return;
        }
        if (object->thread() != thread() || thread() != QThread::currentThread()) {
            qWarning("QtXaml: registerTimer: timers cannot be started from another thread");
            return;
        }

        Timer entry;
        entry.timer = nullptr;
        entry.interval = interval;
        entry.type = timerType;
        entry.object = object;
        entry.due = m_clock.elapsed() + interval;
        entry.serial = ++m_serial;
        entry.inEvent = false;

        if (interval == 0) {
            // Zero timers run off posted events, so they keep firing inside a
            // nested event loop too and need no DispatcherTimer at all.
            m_timers[timerId] = entry;
            QCoreApplication::postEvent(this, new ZeroTimerEvent(timerId, entry.serial));
            return;
        }

        entry.timer = ref new Windows::UI::Xaml::DispatcherTimer();
        TimeSpan span;
        span.Duration = qint64(interval) * 10000;
        entry.timer->Interval = span;
        // Every Tick activates the whole due list rather than one id, so one
        // place decides whether a timer is due and a Tick and a nested
        // processEvents() can never both fire the same timer.
        entry.timer->Tick += ref new EventHandler<Object ^>([](Object ^, Object ^) {
            if (XamlEventDispatcher *dispatcher = s_dispatcher.load())
                dispatcher->onTick();
        });
        entry.timer->Start();
        m_timers[timerId] = entry;
    }

    bool unregisterTimer(int timerId) override
    {
        if (timerId < 1) {
            qWarning("QtXaml: unregisterTimer: invalid argument");
            return false;
        }
        if (thread() != QThread::currentThread()) {
            qWarning("QtXaml: unregisterTimer: timers cannot be stopped from another thread");
            return false;
        }
        auto it = m_timers.find(timerId);
        if (it == m_timers.end())
            return false;
        // A ZeroTimerEvent already in the queue outlives this. Its serial no
        // longer matches anything, so fireZeroTimer() drops it.
        if (it->second.timer)
            it->second.timer->Stop();
        m_timers.erase(it);
        return true;
    }

    bool unregisterTimers(QObject *object) override
    {
        if (!object) {
            qWarning("QtXaml: unregisterTimers: invalid argument");
            return false;
        }
        if (object->thread() != thread() || thread() != QThread::currentThread()) {
            qWarning("QtXaml: unregisterTimers: timers cannot be stopped from another thread");
            return false;
        }
        bool found = false;
        for (auto it = m_timers.begin(); it != m_timers.end();) {
            if (it->second.object == object) {
                if (it->second.timer)
                    it->second.timer->Stop();
                it = m_timers.erase(it);
                found = true;
            } else {
                ++it;
            }
        }
        return found;
    }

    QList<TimerInfo> registeredTimers(QObject *object) const override
    {
        QList<TimerInfo> timers;
        for (const auto &entry : m_timers) {
            if (entry.second.object == object)
                timers.append(TimerInfo(entry.first, entry.second.interval, entry.second.type));
        }
        return timers;
    }

    int remainingTime(int timerId) override
    {
        auto it = m_timers.find(timerId);
        if (it == m_timers.end())
            return -1;
        return int(qMax<qint64>(0, it->second.due - m_clock.elapsed()));
    }

    bool registerEventNotifier(QWinEventNotifier *) override
    {
        return false;
    }

    void unregisterEventNotifier(QWinEventNotifier *) override
    {
    }

    // Called from any thread whenever an event is posted to this thread.
    void wakeUp() override
    {
        if (!m_scheduled.testAndSetOrdered(0, 1))
            return;
        try {
            // A C++/CX delegate is agile, which is what lets a worker thread hand
            // it to the UI thread's dispatcher. QtNetwork depends on this path:
            // the WinRT read completion runs on a thread pool thread and posts
            // its result to the UI thread through a queued connection.
            m_dispatcher->RunAsync(CoreDispatcherPriority::Normal, ref new DispatchedHandler([]() {
                if (XamlEventDispatcher *dispatcher = s_dispatcher.load())
                    dispatcher->pump();
            }));
        } catch (Exception ^) {
            // The window is going away (RPC_E_DISCONNECTED and friends). Clearing
            // the flag is what matters: left set, it would silently stop event
            // delivery for the rest of the process.
            m_scheduled.storeRelease(0);
        }
    }

    // processEvents() never blocks, so there is nothing to interrupt.
    void interrupt() override
    {
    }

    void flush() override
    {
    }

protected:
    bool event(QEvent *e) override
    {
        if (e->type() == kZeroTimerEventType) {
            fireZeroTimer(static_cast<ZeroTimerEvent *>(e));
            return true;
        }
        return QAbstractEventDispatcher::event(e);
    }

private:
    struct Timer
    {
        Windows::UI::Xaml::DispatcherTimer ^timer;  // null for a zero timer
        int interval;
        Qt::TimerType type;
        QObject *object;
        qint64 due;
        quint64 serial;
        bool inEvent;
    };

    void pump()
    {
        DeliveryScope scope;
        m_scheduled.storeRelease(0);

        // Deletes requested from outside Qt event delivery - XAML code-behind, or
        // another thread - carry loop level 0, and only an explicit DeferredDelete
        // pass ever delivers those. Draining them here, before any slot runs, is
        // what keeps them from being delivered later from inside a nested event
        // loop that a slot entered, with that slot's own object on the stack.
        // A native exec() loop cannot reach that state.
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);

        processEvents(QEventLoop::AllEvents);

        // deleteLater() from the slots above: delivered now that the stack is
        // clean again, which is the point a native loop would reach it too.
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }

    void onTick()
    {
        DeliveryScope scope;
        activateTimers(Scheduled);
    }

    // The Tick is the schedule; processEvents() is only a catch-up for the case
    // where no Tick can arrive at all, and the two are deliberately not held to
    // the same test.
    //
    //   Scheduled    a Tick arrived. DispatcherTimer rounds its interval up to
    //                the compositor frame and runs off a different clock than
    //                QElapsedTimer, so a Tick can land a fraction early; with no
    //                slack a systematic skew would drop every single one.
    //
    //   StarvedOnly  a nested event loop is pumping. Only timers that have
    //                missed a whole period are fired, so a timer whose Tick is
    //                merely a little way off is left alone - firing it early
    //                here would reset its due time early too, and a short
    //                repeating timer would drift faster than its interval.
    enum ActivationMode { Scheduled, StarvedOnly };

    static const qint64 kTickSlack = 2;

    qint64 activationCutoff(const Timer &entry, ActivationMode mode, qint64 now) const
    {
        return mode == Scheduled ? now + kTickSlack : now - entry.interval;
    }

    bool hasStarvedTimer() const
    {
        const qint64 now = m_clock.elapsed();
        for (const auto &entry : m_timers) {
            if (entry.second.timer && !entry.second.inEvent
                && entry.second.due <= activationCutoff(entry.second, StarvedOnly, now))
                return true;
        }
        return false;
    }

    int activateTimers(ActivationMode mode)
    {
        // Collected first: firing a timer runs application code that may register
        // or unregister timers, which invalidates the iterators.
        const qint64 now = m_clock.elapsed();
        std::vector<int> due;
        for (const auto &entry : m_timers) {
            if (entry.second.timer && !entry.second.inEvent
                && entry.second.due <= activationCutoff(entry.second, mode, now))
                due.push_back(entry.first);
        }

        int fired = 0;
        for (size_t i = 0; i < due.size(); ++i) {
            if (fireTimer(due[i]))
                ++fired;
        }
        return fired;
    }

    bool fireTimer(int timerId)
    {
        auto it = m_timers.find(timerId);
        if (it == m_timers.end() || it->second.inEvent)
            return false;

        // Coarse by nature here: a timer starved by a blocked UI thread catches
        // up with one tick, it does not replay the ones it missed.
        it->second.due = m_clock.elapsed() + it->second.interval;
        it->second.inEvent = true;
        const quint64 serial = it->second.serial;
        QObject *object = it->second.object;

        QTimerEvent event(timerId);
        QCoreApplication::sendEvent(object, &event);

        // The slot may have stopped this timer, restarted it (new serial), or
        // deleted its object: look the entry up again before touching it.
        it = m_timers.find(timerId);
        if (it != m_timers.end() && it->second.serial == serial)
            it->second.inEvent = false;
        return true;
    }

    void fireZeroTimer(ZeroTimerEvent *e)
    {
        DeliveryScope scope;
        auto it = m_timers.find(e->timerId);
        if (it == m_timers.end() || it->second.serial != e->serial || it->second.inEvent)
            return;     // stopped, or the id already belongs to another timer

        it->second.inEvent = true;
        QObject *object = it->second.object;
        QTimerEvent timerEvent(e->timerId);
        QCoreApplication::sendEvent(object, &timerEvent);

        it = m_timers.find(e->timerId);
        if (it == m_timers.end() || it->second.serial != e->serial)
            return;
        it->second.inEvent = false;
        // Keep going only while it is still a zero timer: restarting the QTimer
        // with a real interval replaces the entry with a DispatcherTimer one.
        if (it->second.interval == 0)
            QCoreApplication::postEvent(this, new ZeroTimerEvent(e->timerId, e->serial));
    }

    CoreDispatcher ^m_dispatcher;
    QAtomicInt m_scheduled;
    QElapsedTimer m_clock;
    quint64 m_serial;
    std::unordered_map<int, Timer> m_timers;
};

// Qt 5.8 has no std::hash<QString>: keys are the same UTF-16 data as std::wstring.
std::wstring keyOf(const QString &name)
{
    return std::wstring(reinterpret_cast<const wchar_t *>(name.utf16()), size_t(name.size()));
}

struct Registry
{
    std::unordered_map<std::wstring, QPointer<QObject> > instances;
    std::unordered_map<std::wstring, std::function<QObject *()> > factories;
};

Registry &registry()
{
    static Registry instance;
    return instance;
}

// QObject -> proxy identity map, so a QObject always yields the same XAML object.
struct CacheEntry
{
    QPointer<QObject> guard;
    WeakReference proxy;
    bool isModel;
};

typedef std::unordered_map<QObject *, CacheEntry> ProxyCache;

// Single-entry memo in front of the cache; see qx::wrap().
QObject *s_lastWrapped = nullptr;
Object ^s_lastProxy;

ProxyCache &proxyCache()
{
    static ProxyCache cache;
    return cache;
}

Object ^resolveEntry(const CacheEntry &entry)
{
    if (entry.isModel)
        return entry.proxy.Resolve<QtXaml::QModelProxy>();
    return entry.proxy.Resolve<QtXaml::QObjectProxy>();
}

void pruneCache()
{
    ProxyCache &cache = proxyCache();
    for (auto it = cache.begin(); it != cache.end();) {
        if (it->second.guard.isNull() || resolveEntry(it->second) == nullptr) {
            if (s_lastWrapped == it->first) {
                s_lastWrapped = nullptr;
                s_lastProxy = nullptr;
            }
            it = cache.erase(it);
        } else {
            ++it;
        }
    }
}

const qint64 kWinRtEpochOffsetMs = 11644473600000LL; // 1601-01-01 -> 1970-01-01

// Tears Qt down on the UI thread. Order matters:
//   aboutToQuit -> flush queued events -> delete application objects (dispatcher still alive)
//   -> delete QCoreApplication (deletes the dispatcher last).
// XAML may keep proxies after this; they only hold QPointers and become inert.
void shutdown()
{
    if (s_state != Running)
        return;
    // Never from another thread, and never from inside Qt event delivery:
    // the object whose slot is running would be deleted under its own feet.
    if (!s_uiDispatcher->HasThreadAccess || s_deliveryDepth > 0) {
        s_uiDispatcher->RunAsync(CoreDispatcherPriority::Normal, ref new DispatchedHandler([]() { shutdown(); }));
        return;
    }
    s_state = ShuttingDown;
    QCoreApplication *app = QCoreApplication::instance();

    // 1. Application code saves state and stops its workers.
    QMetaObject::invokeMethod(app, "aboutToQuit", Qt::DirectConnection);

    // 2. Deliver what is already queued: results from worker threads, deleteLater().
    QCoreApplication::sendPostedEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);

    // 3. Application objects die while the event dispatcher still exists, so their
    //    timers and connections are torn down the normal way.
    //    ~QCoreApplication would delete them only after detaching the dispatcher.
    QAbstractEventDispatcher *dispatcher = s_dispatcher.load();
    std::vector<QPointer<QObject> > children;
    children.reserve(size_t(app->children().size()));
    for (QObject *child : app->children()) {
        if (child != dispatcher)
            children.push_back(child);
    }
    for (const QPointer<QObject> &child : children)
        delete child.data();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);

    registry().instances.clear();
    registry().factories.clear();
    proxyCache().clear();
    s_lastWrapped = nullptr;
    s_lastProxy = nullptr;

    // 4. QCoreApplication; the dispatcher is its child and goes last.
    delete app;
    s_state = Finished;
    s_uiDispatcher = nullptr;
}

} // namespace

// ---------------------------------------------------------------------------
// Runtime

void qx::initialize()
{
    if (s_state != NotStarted)
        return;
    CoreWindow ^window = CoreWindow::GetForCurrentThread();
    if (!window)
        throw ref new FailureException(L"qx::initialize() must be called on the XAML UI thread");
    s_uiDispatcher = window->Dispatcher;

    // Constructing the first QObject here makes this thread Qt's main thread.
    XamlEventDispatcher *dispatcher = new XamlEventDispatcher(window->Dispatcher);
    s_dispatcher.store(dispatcher);
    QThread::currentThread()->setEventDispatcher(dispatcher);

    static int argc = 1;
    static char arg0[] = "QtXaml";
    static char *argv[] = { arg0, nullptr };
    new QCoreApplication(argc, argv);
    s_state = Running;

    // Application::Exit() closes the window: tear Qt down while the UI thread still runs.
    if (Windows::UI::Xaml::Window ^xamlWindow = Windows::UI::Xaml::Window::Current) {
        xamlWindow->Closed += ref new Windows::UI::Xaml::WindowClosedEventHandler(
            [](Object ^, CoreWindowEventArgs ^) { shutdown(); });
    }
}

void qx::quit()
{
    if (s_state != Running)
        return;
    // Always deferred: the caller may be a slot of an object that shutdown() deletes.
    s_uiDispatcher->RunAsync(CoreDispatcherPriority::Normal, ref new DispatchedHandler([]() {
        shutdown();
        Windows::UI::Xaml::Application::Current->Exit();
    }));
}

bool qx::isRunning()
{
    return s_state == Running;
}

bool qx::isXamlThread()
{
    return CoreWindow::GetForCurrentThread() != nullptr;
}

void qx::registerInstance(const QString &name, QObject *object)
{
    if (s_state != Running || !object)
        return;
    // Parentless UI-thread objects are owned by the runtime and deleted on shutdown.
    if (!object->parent() && object->thread() == QThread::currentThread())
        object->setParent(QCoreApplication::instance());
    registry().instances[keyOf(name)] = object;
}

void qx::registerFactory(const QString &name, const std::function<QObject *()> &factory)
{
    if (s_state != Running)
        return;
    registry().factories[keyOf(name)] = factory;
}

QObject *qx::resolve(const QString &name)
{
    if (s_state != Running)
        return nullptr;
    Registry &r = registry();
    const std::wstring key = keyOf(name);
    auto instance = r.instances.find(key);
    if (instance != r.instances.end() && !instance->second.isNull())
        return instance->second.data();
    auto factory = r.factories.find(key);
    if (factory == r.factories.end())
        return nullptr;
    QObject *object = factory->second();
    if (object && !object->parent() && object->thread() == QThread::currentThread())
        object->setParent(QCoreApplication::instance());
    return object;
}
// ---------------------------------------------------------------------------
// Wrapping

Object ^qx::wrap(QObject *object)
{
    if (!object || s_state != Running)
        return nullptr;

    // Resolving a WeakReference is a QueryInterface, and a nested binding path
    // like {Binding client.chat.text} wraps the same intermediate objects over and
    // over. One slot of memo removes that call from the repeated case. It holds a
    // strong reference, so the last object handed to XAML keeps its proxy alive
    // until the next wrap of a different object - which is what XAML itself is
    // doing with that proxy anyway.
    // WhatsAppUWP: the memo keys on a raw address, and a page's view deleted
    // with deleteLater can be followed by the next page's view at the same
    // address with no wrap() in between - the stale proxy (null target) would
    // come back. The proxy's own QPointer says whether it still points here.
    if (s_lastWrapped == object && s_lastProxy != nullptr && qx::unwrap(s_lastProxy) == object)
        return s_lastProxy;

    ProxyCache &cache = proxyCache();
    auto it = cache.find(object);
    if (it != cache.end() && it->second.guard.data() == object) {
        if (Object ^existing = resolveEntry(it->second)) {
            s_lastWrapped = object;
            s_lastProxy = existing;
            return existing;
        }
    }

    CacheEntry entry;
    entry.guard = object;
    Object ^proxy;
    if (QAbstractItemModel *model = qobject_cast<QAbstractItemModel *>(object)) {
        proxy = ref new QtXaml::QModelProxy(model);
        entry.isModel = true;
    } else {
        proxy = ref new QtXaml::QObjectProxy(object);
        entry.isModel = false;
    }
    entry.proxy = WeakReference(proxy);
    cache[object] = entry;
    s_lastWrapped = object;
    s_lastProxy = proxy;

    static size_t nextPrune = 64;
    if (cache.size() >= nextPrune) {
        pruneCache();
        nextPrune = qMax<size_t>(64, cache.size() * 2);
    }
    return proxy;
}

QObject *qx::unwrap(Object ^value)
{
    if (QtXaml::QObjectProxy ^proxy = dynamic_cast<QtXaml::QObjectProxy ^>(value))
        return proxy->target();
    if (QtXaml::QModelProxy ^model = dynamic_cast<QtXaml::QModelProxy ^>(value))
        return model->target();
    return nullptr;
}

int qx::rowOf(Object ^item)
{
    QtXaml::QModelItem ^modelItem = dynamic_cast<QtXaml::QModelItem ^>(item);
    return modelItem ? modelItem->row() : -1;
}

// ---------------------------------------------------------------------------
// Value conversion

Object ^qx::toXaml(const QVariant &value)
{
    const int type = value.userType();
    // The cases whose stored representation is exactly the type being boxed read it
    // through constData(). QVariant::toInt() and friends are fast for an exact
    // match, but toString() still copies the QString, and the narrow and
    // convertible types below are the only ones that need the conversion path.
    switch (type) {
    case QMetaType::UnknownType:
        return nullptr;
    case QMetaType::Bool:
        return PropertyValue::CreateBoolean(*static_cast<const bool *>(value.constData()));
    case QMetaType::Int:
        return PropertyValue::CreateInt32(*static_cast<const int *>(value.constData()));
    case QMetaType::Short:
    case QMetaType::Long:
    case QMetaType::Char:
    case QMetaType::SChar:
        return PropertyValue::CreateInt32(value.toInt());
    case QMetaType::UInt:
        return PropertyValue::CreateUInt32(*static_cast<const uint *>(value.constData()));
    case QMetaType::UShort:
    case QMetaType::ULong:
    case QMetaType::UChar:
        return PropertyValue::CreateUInt32(value.toUInt());
    case QMetaType::LongLong:
        return PropertyValue::CreateInt64(*static_cast<const qlonglong *>(value.constData()));
    case QMetaType::ULongLong:
        return PropertyValue::CreateUInt64(*static_cast<const qulonglong *>(value.constData()));
    case QMetaType::Float:
        return PropertyValue::CreateDouble(double(*static_cast<const float *>(value.constData())));
    case QMetaType::Double:
        return PropertyValue::CreateDouble(*static_cast<const double *>(value.constData()));
    case QMetaType::QString:
        return str(*static_cast<const QString *>(value.constData()));
    case QMetaType::QByteArray:
    case QMetaType::QChar:
    case QMetaType::QUrl:
        return str(value.toString());
    case QMetaType::QDateTime:
    case QMetaType::QDate: {
        DateTime dateTime;
        dateTime.UniversalTime = (value.toDateTime().toMSecsSinceEpoch() + kWinRtEpochOffsetMs) * 10000;
        return PropertyValue::CreateDateTime(dateTime);
    }
    case QMetaType::QStringList:
    case QMetaType::QVariantList: {
        // Built natively, then moved into the WinRT collection in one go.
        const QVariantList source = value.toList();
        std::vector<Object ^> items;
        items.reserve(size_t(source.size()));
        for (const QVariant &item : source)
            items.push_back(toXaml(item));
        return ref new Platform::Collections::Vector<Object ^>(std::move(items));
    }
    case QMetaType::QVariantMap:
    case QMetaType::QVariantHash: {
        const QVariantMap source = value.toMap();
        std::map<String ^, Object ^> items;
        for (auto it = source.constBegin(); it != source.constEnd(); ++it)
            items.insert(std::make_pair(str(it.key()), toXaml(it.value())));
        return ref new Platform::Collections::Map<String ^, Object ^>(std::move(items));
    }
    case QMetaType::QObjectStar:
        return wrap(*static_cast<QObject *const *>(value.constData()));
    default:
        if (QMetaType::typeFlags(type) & QMetaType::PointerToQObject)
            return wrap(*static_cast<QObject *const *>(value.constData()));
        if (value.canConvert<QString>())
            return str(value.toString());
        return nullptr;
    }
}

QVariant qx::fromXaml(Object ^value)
{
    if (value == nullptr)
        return QVariant();

    // IPropertyValue first: every cast here is a QueryInterface, and a two-way
    // binding writing a string or a bool back is by far the common case. unwrap()
    // costs two casts of its own, so it goes after.
    if (IPropertyValue ^property = dynamic_cast<IPropertyValue ^>(value)) {
        switch (property->Type) {
        case PropertyType::Boolean:
            return property->GetBoolean();
        case PropertyType::UInt8:
            return uint(property->GetUInt8());
        case PropertyType::Int16:
            return int(property->GetInt16());
        case PropertyType::UInt16:
            return uint(property->GetUInt16());
        case PropertyType::Int32:
            return property->GetInt32();
        case PropertyType::UInt32:
            return property->GetUInt32();
        case PropertyType::Int64:
            return qlonglong(property->GetInt64());
        case PropertyType::UInt64:
            return qulonglong(property->GetUInt64());
        case PropertyType::Single:
            return double(property->GetSingle());
        case PropertyType::Double:
            return property->GetDouble();
        case PropertyType::Char16:
            return QChar(ushort(property->GetChar16()));
        case PropertyType::String:
            return str(property->GetString());
        case PropertyType::DateTime:
            return QDateTime::fromMSecsSinceEpoch(property->GetDateTime().UniversalTime / 10000 - kWinRtEpochOffsetMs);
        case PropertyType::TimeSpan:
            return qlonglong(property->GetTimeSpan().Duration / 10000);
        default:
            return QVariant();
        }
    }

    if (QObject *object = unwrap(value))
        return QVariant::fromValue(object);

    if (auto iterable = dynamic_cast<Windows::UI::Xaml::Interop::IBindableIterable ^>(value)) {
        QVariantList list;
        for (auto it = iterable->First(); it->HasCurrent; it->MoveNext())
            list.append(fromXaml(it->Current));
        return list;
    }
    return QVariant();
}
