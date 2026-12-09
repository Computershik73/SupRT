#include "host/dispatcher.h"

#include <utility>

namespace sup::host {

Dispatcher::Dispatcher() : thread_([this] { run(); }) {}

Dispatcher::~Dispatcher()
{
    stop();
}

bool Dispatcher::post(std::function<void()> fn)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_)
            return false;
        queue_.push_back(std::move(fn));
    }
    wake_.notify_one();
    return true;
}

bool Dispatcher::postAfter(std::chrono::milliseconds delay, std::function<void()> fn)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_)
            return false;
        timers_.emplace(Clock::now() + delay, std::move(fn));
    }
    wake_.notify_one();
    return true;
}

void Dispatcher::stop()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
    }
    wake_.notify_one();
    if (thread_.joinable())
        thread_.join();
}

void Dispatcher::run()
{
    for (;;) {
        std::function<void()> fn;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            for (;;) {
                if (!queue_.empty()) {
                    fn = std::move(queue_.front());
                    queue_.pop_front();
                    break;
                }
                if (stopping_)
                    return;  // everything queued has run; timers not due are dropped
                if (!timers_.empty() && timers_.begin()->first <= Clock::now()) {
                    fn = std::move(timers_.begin()->second);
                    timers_.erase(timers_.begin());
                    break;
                }
                if (timers_.empty())
                    wake_.wait(lock);
                else
                    wake_.wait_until(lock, timers_.begin()->first);
            }
        }
        fn();  // jobs catch their own exceptions (CoreHost)
    }
}

}  // namespace sup::host
