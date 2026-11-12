#pragma once

// What the main page's title says about the connection (spec UI §5.2,
// MainPageTitlePanel's status line), apart from XAML so the host tests cover
// it: nothing while connected; "waiting for network" when the phone has none
// or the core cannot reach the server; "connecting" until the core has
// answered Hello and while it connects; "syncing" after the wizard's sign-in
// while the phone still sends its chats.
//
// SupRT's SyncState (protocol 18) says what the phone's history chunks carry
// and when the recent history is in: done ends the watch at once, and while
// the messages are still coming (sending) quiet does not end it - for at most
// kSyncHeldMs, as a FULL sync has no end of its own. Without SyncState (a
// session with no history to send) SyncWatch takes the sync for done once
// Changed frames stop coming for kSyncQuietMs - or never came for kSyncIdleMs.
// The page begins it when the connection opens (again after a drop: time
// offline is not quiet time).
//
// Plain C++11, no WinRT; UI thread only (no lock).

#include <cstdint>

#include "wire/protocol.h"

namespace sup { namespace data {

enum class MainStatus { None, NoNetwork, Connecting, Syncing };

// ready: the core answered Hello. syncing: SyncWatch's word.
MainStatus mainStatus(bool ready, sup::wire::Conn conn, bool networkUp, bool syncing);

const int64_t kSyncQuietMs = 8000;
const int64_t kSyncIdleMs = 30000;
const int64_t kSyncHeldMs = 150000;  // baileys says "paused" after 120 s without a chunk

class SyncWatch
{
public:
    SyncWatch() : active_(false), seen_(false), held_(false), sinceMs_(0) {}

    void begin(int64_t nowMs);      // the connection opened with the first sync still due
    void onChanged(int64_t nowMs);  // a Changed frame
    // A SyncState: the messages still coming, or the history in.
    void onSync(bool sending, bool done, int64_t nowMs);
    bool active() const { return active_; }
    // Still syncing; false ends the watch (until the next begin).
    bool syncing(int64_t nowMs);

private:
    bool active_;
    bool seen_;        // a Changed came since begin
    bool held_;        // the core says the messages are still coming
    int64_t sinceMs_;  // begin, or the last Changed
};

}} // namespace sup::data
