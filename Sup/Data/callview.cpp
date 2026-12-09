#include "Data/callview.h"

#include "Data/preview.h"

#include <string.h>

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

bool startsWith(const std::string &s, const char *prefix)
{
    return s.compare(0, strlen(prefix), prefix) == 0;
}

// A call declined, unanswered or broken: the red background (M5 spec §3).
// The core's own "failed" set (callbook's unanswered) plus a decline and no
// answer for either side; an ordinary hang-up keeps the background.
bool badEnd(const std::string &reason)
{
    return reason == "rejected" || reason == "timeout" || reason == "busy" || reason == "send_failed" ||
        startsWith(reason, "relay_") || startsWith(reason, "media_") || startsWith(reason, "server:");
}

} // namespace

CallView callView(const sup::wire::CallState &s, int64_t nowMs)
{
    CallView v;
    v.screen = CallScreen::InCall;
    v.ringtone = false;
    v.ringback = false;
    v.audio = false;
    v.tint = CallTint::Sup;
    v.videoCall = false;
    v.peerCameraOff = false;
    switch (s.phase)
    {
    case sup::wire::CallPhase::Calling:
        v.labelKey = "CallScreenLabelDialing";
        break;
    case sup::wire::CallPhase::Ringing:
        if (s.incoming)
        {
            v.screen = CallScreen::Incoming;
            v.labelKey = s.video ? "SupCallLabelIncomingVideo" : "CallScreenLabelIncomingCall";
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
    if (s.phase == sup::wire::CallPhase::Active)
        v.tint = CallTint::Photo;
    else if (s.phase == sup::wire::CallPhase::Ended)
        v.tint = badEnd(s.reason) ? CallTint::Error : CallTint::Keep;
    v.videoCall = s.video || s.sendingVideo || s.peerVideo;
    v.peerCameraOff = v.videoCall && s.phase == sup::wire::CallPhase::Active && !s.peerVideo;
    return v;
}

}} // namespace sup::data
