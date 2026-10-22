#include "session/heartbeat.h"

#include <chrono>
#include <condition_variable>
#include <mutex>

namespace sup::session {

namespace {

class TimerHeartbeat : public Heartbeat {
public:
    bool wait(int minSec, int) override
    {
        std::unique_lock<std::mutex> lk(m_);
        cv_.wait_for(lk, std::chrono::seconds(minSec), [this] { return cancelled_; });
        return !cancelled_;
    }
    void cancel() override
    {
        {
            std::lock_guard<std::mutex> lk(m_);
            cancelled_ = true;
        }
        cv_.notify_all();
    }

private:
    std::mutex m_;
    std::condition_variable cv_;
    bool cancelled_ = false;
};

} // namespace

std::unique_ptr<Heartbeat> makeHeartbeat()
{
    // SupRT: no libiphb; WinRT keep-alive triggers are phase 2+. The phone
    // freezes the app when it is not in front, so a timer is all it needs.
    return std::unique_ptr<Heartbeat>(new TimerHeartbeat);
}

} // namespace sup::session
