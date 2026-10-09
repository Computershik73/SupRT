#include "pch_qt.h"
#include "wa/corecall.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QThread>

namespace wa {

// Поток очереди: берёт задания, пока очередь не остановят.
class CallLaneThread : public QThread
{
public:
    explicit CallLaneThread(CallLane *lane) : lane_(lane) {}

protected:
    void run() override
    {
        std::function<void ()> job;
        while (lane_->next(&job)) {
            job();
            job = std::function<void ()>();   // захваченное отпускается здесь, на этом потоке
        }
    }

private:
    CallLane *lane_;
};

namespace {

// Тип события регистрируется при загрузке модуля, до первого потока:
// статическая переменная функции в MSVC 2013 не потокобезопасна.
const QEvent::Type kCallEvent = QEvent::Type(QEvent::registerEventType());

} // namespace

// ----- CallLane -----

CallLane::CallLane(const QString &name, int threads)
    : name_(name)
    , stopping_(false)
    , started_(false)
{
    for (int i = 0; i < threads; ++i) {
        QThread *thread = new CallLaneThread(this);
        thread->setObjectName(threads > 1 ? name + QLatin1Char('-') + QString::number(i + 1) : name);
        threads_.push_back(thread);
    }
}

CallLane::~CallLane()
{
    if (stop(2000)) {
        for (size_t i = 0; i < threads_.size(); ++i)
            delete threads_[i];
    }
    // Иначе поток ещё в вызове ядра: удалить работающий QThread нельзя,
    // он остаётся до конца процесса.
}

void CallLane::start()
{
    QMutexLocker lock(&mutex_);
    if (started_ || stopping_)
        return;
    started_ = true;
    for (size_t i = 0; i < threads_.size(); ++i)
        threads_[i]->start();
}

void CallLane::post(const std::function<void ()> &job)
{
    QMutexLocker lock(&mutex_);
    if (stopping_)
        return;
    jobs_.push_back(job);
    wake_.wakeOne();
}

bool CallLane::stop(unsigned long waitMs)
{
    {
        QMutexLocker lock(&mutex_);
        stopping_ = true;
        jobs_.clear();
        wake_.wakeAll();
    }
    bool finished = true;
    for (size_t i = 0; i < threads_.size(); ++i) {
        if (!threads_[i]->wait(waitMs))
            finished = false;
    }
    return finished;
}

bool CallLane::next(std::function<void ()> *job)
{
    QMutexLocker lock(&mutex_);
    while (jobs_.empty() && !stopping_)
        wake_.wait(&mutex_);
    if (stopping_)
        return false;
    *job = jobs_.front();
    jobs_.pop_front();
    return true;
}

// ----- CallEvent -----

CallEvent::CallEvent(const QPointer<QObject> &guard, bool unguarded, const std::function<void ()> &fn)
    : QEvent(kCallEvent)
    , guard_(guard)
    , unguarded_(unguarded)
    , fn_(fn)
{
}

QEvent::Type CallEvent::eventType()
{
    return kCallEvent;
}

bool CallEvent::run(QEvent *event)
{
    if (event->type() != kCallEvent)
        return false;
    CallEvent *call = static_cast<CallEvent *>(event);
    if (call->fn_ && (call->unguarded_ || call->guard_))
        call->fn_();
    return true;
}

// ----- CallHome -----

void CallHome::post(const QPointer<QObject> &guard, const std::function<void ()> &fn)
{
    QCoreApplication::postEvent(this, new CallEvent(guard, false, fn));
}

void CallHome::postAlways(const std::function<void ()> &fn)
{
    QCoreApplication::postEvent(this, new CallEvent(QPointer<QObject>(), true, fn));
}

bool CallHome::event(QEvent *event)
{
    return CallEvent::run(event) || QObject::event(event);
}

} // namespace wa
