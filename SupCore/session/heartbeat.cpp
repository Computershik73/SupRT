#include "session/heartbeat.h"

#include <windows.h>

namespace sup::session {

namespace {

// SupRT: Sup asks libiphb for a window so the N9 wakes once for every app that
// beats in it. NT's equivalent is a coalescable timer: SetWaitableTimerEx due
// at minSec with a tolerable delay of (maxSec - minSec) lets the kernel move
// the expiry inside the window to fire together with other timers - one wake
// of the CPU and radio instead of several. It matters since the core runs in
// supd.exe around the clock (design 2026-10-27); before, the phone froze the
// app when it was not in front and a plain timer at minSec was enough.
class TimerHeartbeat : public Heartbeat {
public:
    TimerHeartbeat()
        : timer_(CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS)),
          cancel_(CreateEventW(nullptr, TRUE, FALSE, nullptr))
    {
    }
    ~TimerHeartbeat() override
    {
        if (timer_) CloseHandle(timer_);
        if (cancel_) CloseHandle(cancel_);
    }

    // One waiter at a time (Session's heartbeat thread).
    bool wait(int minSec, int maxSec) override
    {
        if (!timer_ || !cancel_)
            return WaitForSingleObject(cancel_, DWORD(minSec) * 1000) != WAIT_OBJECT_0;
        LARGE_INTEGER due;
        due.QuadPart = -10000000LL * minSec;   // relative, 100 ns units
        const ULONG tolerableMs = maxSec > minSec ? ULONG(maxSec - minSec) * 1000 : 0;
        if (!SetWaitableTimerEx(timer_, &due, 0, nullptr, nullptr, nullptr, tolerableMs))
            return WaitForSingleObject(cancel_, DWORD(minSec) * 1000) != WAIT_OBJECT_0;
        HANDLE both[2] = { cancel_, timer_ };   // cancel first: it wins a tie
        return WaitForMultipleObjects(2, both, FALSE, INFINITE) != WAIT_OBJECT_0;
    }
    void cancel() override { SetEvent(cancel_); }

private:
    HANDLE timer_;
    HANDLE cancel_;   // manual-reset: once set, every wait ends at once
};

} // namespace

std::unique_ptr<Heartbeat> makeHeartbeat()
{
    return std::unique_ptr<Heartbeat>(new TimerHeartbeat);
}

} // namespace sup::session
