#include "Data/mainstatus.h"

namespace sup { namespace data {

namespace wire = sup::wire;

MainStatus mainStatus(bool ready, wire::Conn conn, bool networkUp, bool syncing)
{
    if (!networkUp)
        return MainStatus::NoNetwork;
    if (!ready)
        return MainStatus::Connecting;
    switch (conn)
    {
    case wire::Conn::Offline:    return MainStatus::NoNetwork;
    case wire::Conn::Connecting: return MainStatus::Connecting;
    case wire::Conn::Open:       return syncing ? MainStatus::Syncing : MainStatus::None;
    default:                     return MainStatus::None;  // logged out, pairing: the wizard's
    }
}

void SyncWatch::begin(int64_t nowMs)
{
    active_ = true;
    seen_ = false;
    held_ = false;
    sinceMs_ = nowMs;
}

void SyncWatch::onSync(bool sending, bool done, int64_t nowMs)
{
    if (!active_)
        return;
    if (done)
    {
        active_ = false;
        return;
    }
    held_ = sending;
    seen_ = true;
    sinceMs_ = nowMs;
}

void SyncWatch::onChanged(int64_t nowMs)
{
    if (!active_)
        return;
    seen_ = true;
    sinceMs_ = nowMs;
}

bool SyncWatch::syncing(int64_t nowMs)
{
    if (active_ && nowMs - sinceMs_ >= (held_ ? kSyncHeldMs : seen_ ? kSyncQuietMs : kSyncIdleMs))
        active_ = false;
    return active_;
}

}} // namespace sup::data
