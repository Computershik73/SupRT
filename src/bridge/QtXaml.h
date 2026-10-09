#pragma once

// QtXaml - direct bridge between WinRT XAML and Qt's meta-object system.
//
// Qt runs on the XAML UI thread (its event loop is driven by the CoreDispatcher),
// so XAML bindings and C++ code-behind talk to QObjects with plain function calls.
//
//   XAML  {Binding prop}          -> Q_PROPERTY READ / WRITE, NOTIFY -> PropertyChanged
//   XAML  Command="{Binding fn}"  -> Q_INVOKABLE / public slot fn(), guarded by bool canFn
//   XAML  ItemsSource="{Binding model}" -> QAbstractItemModel (roleNames() become properties)
//   XAML  q:Q.Context="name"      -> DataContext = object registered under "name"

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QVariant>
#include <functional>

namespace qx
{
    // Starts Qt on the calling thread, which must be the XAML UI thread. Safe to call repeatedly.
    void initialize();

    // Orderly exit from anywhere (any thread, any slot). On the UI thread, outside of any
    // Qt event delivery: QCoreApplication::aboutToQuit is emitted, queued events are flushed,
    // qApp's children are deleted while the event dispatcher still runs, then qApp itself;
    // finally Application::Exit().
    //
    // Windows Phone 8.1 kills the process right after Application::Exit() (no Window.Closed,
    // no static destructors), and terminates suspended apps without running any code.
    // So: exit through qx::quit(), not Application::Exit(), and save state in
    // Application::Suspending. Never call QCoreApplication::exec()/quit() or delete qApp.
    // (If Window.Closed does fire, as on desktop WinRT, the same teardown runs from there.)
    void quit();

    bool isRunning();
    bool isXamlThread();

    // Name -> object registry used by q:Q.Context in XAML.
    // A parentless object passed to registerInstance() becomes owned by QCoreApplication.
    void registerInstance(const QString &name, QObject *object);
    void registerFactory(const QString &name, const std::function<QObject *()> &factory);
    template <typename T>
    void registerType(const QString &name)
    {
        registerFactory(name, []() -> QObject * { return new T(); });
    }
    // Returns the registered instance, or a new object from the registered factory.
    QObject *resolve(const QString &name);

    // QObject <-> XAML object. wrap() returns the same proxy for the same QObject while it is alive.
    Platform::Object ^wrap(QObject *object);
    QObject *unwrap(Platform::Object ^value);
    template <typename T>
    T *unwrap(Platform::Object ^value)
    {
        return qobject_cast<T *>(unwrap(value));
    }
    // Row of a model item (e.g. ItemClickEventArgs::ClickedItem), or -1.
    int rowOf(Platform::Object ^item);

    Platform::Object ^toXaml(const QVariant &value);
    QVariant fromXaml(Platform::Object ^value);

    inline QString str(Platform::String ^s)
    {
        return s ? QString::fromWCharArray(s->Data(), int(s->Length())) : QString();
    }
    inline Platform::String ^str(const QString &s)
    {
        // constData(), not utf16(): the latter guarantees a terminating null and
        // will detach a QString built with fromRawData() to provide one, which the
        // length-taking String constructor does not need.
        // An empty String^ is a null HSTRING, so the empty case allocates nothing.
        if (s.isEmpty())
            return ref new Platform::String();
        return ref new Platform::String(reinterpret_cast<const wchar_t *>(s.constData()), s.size());
    }
}
