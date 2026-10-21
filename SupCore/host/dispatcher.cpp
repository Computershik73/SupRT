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
            wake_.wait(lock, [this] { return stopping_ || !queue_.empty(); });
            if (queue_.empty())
                return;  // stopping, and everything queued has run
            fn = std::move(queue_.front());
            queue_.pop_front();
        }
        fn();  // jobs catch their own exceptions (CoreHost)
    }
}

}  // namespace sup::host
