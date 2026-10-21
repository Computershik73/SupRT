#pragma once

// The core's sup-dispatch thread (spec §5.2): what Sup's daemon ran on its
// QCoreApplication main loop. Every command arrives here, and every frame
// leaves through here, so the app's callback is called from one thread, one
// call at a time (Shared/sup_core.h). It never blocks on the network or the
// disk - slow work goes to the session, writer and lane threads.

#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>

namespace sup::host {

class Dispatcher {
public:
    Dispatcher();
    ~Dispatcher();  // stop()
    Dispatcher(const Dispatcher &) = delete;
    Dispatcher &operator=(const Dispatcher &) = delete;

    // Queues fn for the dispatch thread; false once stopping.
    bool post(std::function<void()> fn);
    // Runs what is queued, then joins. Safe to call twice; never from the
    // dispatch thread itself.
    void stop();
    bool onThread() const { return std::this_thread::get_id() == thread_.get_id(); }

private:
    void run();

    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<std::function<void()>> queue_;
    bool stopping_ = false;
    std::thread thread_;
};

}  // namespace sup::host
