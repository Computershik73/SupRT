#include "ops/lane.h"

#include <chrono>

#include "log/log.h"
#include "threading/thread.h"

namespace sup::ops {

Lane::Lane(std::string name, Order order, int workers)
    : name_(std::move(name))
    , queue_(order == Order::Lifo)
{
    for (int i = 0; i < workers; ++i) threads_.emplace_back([this] { run(); });
}

Lane::~Lane() { stop(); }

void Lane::post(std::function<void()> job)
{
    if (!queue_.push(std::move(job))) SUP_WARN("ops") << name_.c_str() << "stopped: job dropped";
}

void Lane::stop()
{
    queue_.close();
    for (std::thread &t : threads_)
        if (t.joinable()) t.join();
}

void Lane::run()
{
    setThreadName(name_.c_str());
    for (;;) {
        std::optional<std::function<void()>> job = queue_.pop(std::chrono::hours(1));
        if (!job) {
            if (queue_.closed()) return;
            continue;
        }
        try {
            (*job)();
        } catch (const std::exception &e) {
            SUP_WARN("ops") << name_.c_str() << "job failed:" << e.what();
        } catch (...) {
            SUP_WARN("ops") << name_.c_str() << "job failed";
        }
    }
}

} // namespace sup::ops
