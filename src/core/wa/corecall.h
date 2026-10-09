#pragma once

// Вызовы ядра не на потоке окна: очередь заданий и возврат результата.
//
// Любая функция WaCore может ждать сети (wa_core.h), а поток окна ждать не
// должен никогда - на нём живут и XAML, и весь Qt (мост гонит цикл событий
// Qt диспетчером CoreDispatcher). Поэтому вызов - это замыкание в очереди
// рабочего потока, а результат - замыкание, отправленное обратно на поток
// окна событием Qt (QCoreApplication::postEvent).
//
// Почему событие, а не сигнал или invokeMethod: в Qt 5.6 нет
// QMetaObject::invokeMethod с функтором (он с 5.10), а сигнал через потоки
// потребовал бы регистрации типов. Событие доставляет std::function как есть;
// мост будит поток окна сам (Runtime.cpp, wakeUp через RunAsync).
//
// CallLane - очередь FIFO на одном или нескольких потоках QThread (не
// std::thread: у среды исполнения приложений WP8.1 нет _beginthreadex, а
// QThread 5.6.3 стоит на CreateThread). Несколько потоков на одной очереди -
// это «не больше N вызовов разом» (аватарки: два, как у C#-клиента).
//
// MSVC 2013 не делает статические переменные функций потокобезопасными:
// задания не должны полагаться на них. Общее состояние - в членах, созданных
// на потоке окна.
//
// stop() отбрасывает не начатое, даёт доработать начатому и ждёт не дольше
// заданного: вызов ядра, ждущий сети, может держать поток долго, и при выходе
// из приложения ждать его незачем - процесс всё равно завершит система.

#include <QtCore/QEvent>
#include <QtCore/QObject>
#include <QtCore/QMutex>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtCore/QWaitCondition>

#include <deque>
#include <functional>
#include <vector>

class QThread;

namespace wa {

class CallLane
{
public:
    CallLane(const QString &name, int threads);
    ~CallLane();

    void start();
    // С любого потока. После stop() задания молча отбрасываются.
    void post(const std::function<void ()> &job);
    // true - все потоки завершились за waitMs.
    bool stop(unsigned long waitMs);

private:
    friend class CallLaneThread;
    bool next(std::function<void ()> *job);

    QString name_;
    QMutex mutex_;
    QWaitCondition wake_;
    std::deque<std::function<void ()> > jobs_;
    std::vector<QThread *> threads_;
    bool stopping_;
    bool started_;

    CallLane(const CallLane &);
    CallLane &operator=(const CallLane &);
};

// Замыкание, доставляемое на поток получателя событием CallHome.
class CallEvent : public QEvent
{
public:
    // guard - чей результат; если к доставке его уже нет, замыкание не
    // выполняется (страница ушла, модель удалена). unguarded - без проверки.
    CallEvent(const QPointer<QObject> &guard, bool unguarded, const std::function<void ()> &fn);

    static QEvent::Type eventType();
    // true - событие было CallEvent и обработано.
    static bool run(QEvent *event);

private:
    QPointer<QObject> guard_;
    bool unguarded_;
    std::function<void ()> fn_;
};

// Получатель замыканий на потоке окна. Отдельный объект, а не сам WaClient:
// если рабочий поток не остановился за отведённое время (ждёт сети), его
// будущий ответ придёт сюда, а этот объект тогда не удаляется вовсе (см.
// ~WaClient) - ответ найдёт живого получателя и пустой guard.
class CallHome : public QObject
{
public:
    explicit CallHome(QObject *parent = nullptr) : QObject(parent) {}

    // С любого потока. fn не выполняется, если guard к доставке пуст.
    void post(const QPointer<QObject> &guard, const std::function<void ()> &fn);
    // С любого потока; выполняется всегда - получатель проверяет сам (когда
    // ответ надо прибрать и без получателя: открытый поток вложения).
    void postAlways(const std::function<void ()> &fn);

protected:
    bool event(QEvent *event) override;
};

} // namespace wa
