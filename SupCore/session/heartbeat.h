// Keep-alive wake-ups (spec §8, phase 6). On the N9 the IP heartbeat service
// (libiphb) wakes every app that asked for a window at the same moment, so the
// radio and CPU wake once for all of them; elsewhere, a plain timer.
// SupRT: no libiphb - a coalescable NT timer does its job (heartbeat.cpp).
#pragma once
#include <memory>

namespace sup::session {

class Heartbeat {
public:
    virtual ~Heartbeat() = default;
    // Blocks until the next beat: not before minSec, not after maxSec (a timer
    // may fire anywhere in the window). false once cancel() was called (then at
    // once, for good).
    virtual bool wait(int minSec, int maxSec) = 0;
    virtual void cancel() = 0;  // any thread
};

// SupRT: a coalescable waitable timer (Sup: libiphb on the N9).
std::unique_ptr<Heartbeat> makeHeartbeat();

} // namespace sup::session
