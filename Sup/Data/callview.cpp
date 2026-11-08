#include "Data/callview.h"

#include "Data/preview.h"

namespace sup { namespace data {

namespace {

// 2.16 says "ended" for most ends; a declined or unanswered call of ours is
// told apart, as 2.18's labels do.
const char *endLabel(const sup::wire::CallState &s)
{
    if (!s.incoming && s.reason == "rejected")
        return "CallScreenLabelRejected";
    if (!s.incoming && s.reason == "timeout")
        return "CallScreenLabelUnavailable";
    return "CallScreenLabelEnded";
}

} // namespace

CallView callView(const sup::wire::CallState &s, int64_t nowMs)
{
    CallView v;
    v.screen = CallScreen::InCall;
    v.ringtone = false;
    v.ringback = false;
    v.audio = false;
    switch (s.phase)
    {
    case sup::wire::CallPhase::Calling:
        v.labelKey = "CallScreenLabelDialing";
        break;
    case sup::wire::CallPhase::Ringing:
        if (s.incoming)
        {
            v.screen = CallScreen::Incoming;
            v.labelKey = "CallScreenLabelIncomingCall";
            v.ringtone = true;
        }
        else
        {
            v.labelKey = "CallScreenLabelRinging";
            v.ringback = true;
        }
        break;
    case sup::wire::CallPhase::Connecting:
        v.labelKey = "CallScreenLabelConnecting";
        v.audio = true;
        break;
    case sup::wire::CallPhase::Active:
        v.duration = formatDuration(s.startedAt ? static_cast<int>((nowMs - s.startedAt) / 1000) : 0);
        v.audio = true;
        break;
    case sup::wire::CallPhase::Ended:
        v.screen = CallScreen::Ended;
        v.labelKey = endLabel(s);
        break;
    }
    return v;
}

}} // namespace sup::data
