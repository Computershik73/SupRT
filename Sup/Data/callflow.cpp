#include "Data/callflow.h"

namespace sup { namespace data {

namespace wire = sup::wire;

namespace {

bool hasVideo(const wire::CallState &s)
{
    return s.video || s.sendingVideo || s.peerVideo;
}

} // namespace

CallFlow::CallFlow(CallPorts &ports)
    : Machine(&Idle), _ports(ports), _has(false), _speakerOn(false)
{
    name(&Root, "Root");
    name(&Idle, "Idle");
    name(&Live, "Live");
    name(&Dialling, "Dialling");
    name(&Incoming, "Incoming");
    name(&Answering, "Answering");
    name(&Declining, "Declining");
    name(&Outgoing, "Outgoing");
    name(&Connected, "Connected");
    name(&Voice, "Voice");
    name(&Visual, "Visual");
    name(&Hanging, "Hanging");
    name(&Ended, "Ended");
    name(&Abandoned, "Abandoned");
}

void CallFlow::core(const wire::CallState &s)
{
    CallEvent e(Core);
    e.state = s;
    dispatch(e);
}

void CallFlow::place(const std::string &jid, bool video)
{
    CallEvent e(Place);
    e.text = jid;
    e.on = video;
    dispatch(e);
}

void CallFlow::placeFailed(const std::string &jid)
{
    CallEvent e(PlaceFailed);
    e.text = jid;
    dispatch(e);
}

void CallFlow::replyWithText(const std::string &text)
{
    CallEvent e(Reply);
    e.text = text;
    dispatch(e);
}

CallFlow::State CallFlow::stateOf(const wire::CallState &s) const
{
    switch (s.phase)
    {
    case wire::CallPhase::Ended:
        return &Ended;
    case wire::CallPhase::Ringing:
        if (s.incoming)
            return &Incoming;
        return &Outgoing;
    case wire::CallPhase::Calling:
        return &Outgoing;
    default:
        // Once video, the speaker stays: Visual is not left for Voice.
        return hasVideo(s) || in(&Visual) ? &Visual : &Voice;
    }
}

CallFlow::Ret CallFlow::placeNew(const CallEvent &e)
{
    _state = wire::CallState();
    _state.jid = e.text;
    _state.video = e.on;
    _state.sendingVideo = e.on;
    _state.phase = wire::CallPhase::Calling;
    _has = true;
    return tran(&Dialling);
}

CallFlow::Ret CallFlow::Root(CallFlow &me, const CallEvent &e)
{
    switch (e.sig)
    {
    case Core:
    {
        // A call that is not ours while ours is live (the core keeps one): ignored.
        if (me.live() && !me._state.callId.empty() && !me.sameCall(e))
            return me.handled();
        me._state = e.state;
        me._has = true;
        const State target = me.stateOf(e.state);
        return me.in(target) ? me.handled() : me.tran(target);
    }
    case Speaker:
        if (me._ports.setSpeaker(e.on))
            me._speakerOn = e.on;
        return me.handled();
    default:
        return me.super(0);
    }
}

CallFlow::Ret CallFlow::Idle(CallFlow &me, const CallEvent &e)
{
    switch (e.sig)
    {
    case Place:
        return me.placeNew(e);
    default:
        return me.super(&Root);
    }
}

CallFlow::Ret CallFlow::Live(CallFlow &me, const CallEvent &e)
{
    const std::string &id = me._state.callId;
    switch (e.sig)
    {
    case sup::hsm::Entry:
        // The screen off at the ear for as long as the call screen is up -
        // dialling and ringing too, as the phone's dialer - unless on the speaker.
        me._speakerOn = false;
        me._ports.keepScreen(true);
        me._ports.screenOffAtEar(true);
        return me.handled();
    case sup::hsm::Exit:
        me._ports.screenOffAtEar(false);
        me._ports.keepScreen(false);
        me._speakerOn = false;
        return me.handled();
    case Speaker:
        if (me._ports.setSpeaker(e.on))
        {
            me._speakerOn = e.on;
            me._ports.screenOffAtEar(!e.on);
        }
        return me.handled();
    case Hangup:
        me._ports.endCall(id);
        return me.tran(&Hanging);
    case Mute:
        me._ports.setMuted(id, e.on);
        return me.handled();
    case Video:
        me._ports.setVideo(id, e.on);
        return me.handled();
    case Upgrade:
        if (!me._state.upgradeRequested)
            return me.handled();
        me._ports.answerUpgrade(id, e.on);
        if (e.on)
            me._ports.setVideo(id, true);  // accepted: our camera on too, as 2.18
        return me.handled();
    case SwitchCamera:
        if (me._state.sendingVideo)
            me._ports.switchCamera(id);
        return me.handled();
    default:
        return me.super(&Root);
    }
}

CallFlow::Ret CallFlow::Dialling(CallFlow &me, const CallEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.showScreen();
        me._ports.startCall(me._state.jid, me._state.video);
        return me.handled();
    case PlaceFailed:
        if (e.text != me._state.jid)
            return me.handled();
        me._state.phase = wire::CallPhase::Ended;  // the core refused it: no call to wait for
        me._state.reason = "start_failed";
        return me.tran(&Ended);
    case Hangup:
        // No id yet: it ends here now, and in the core when the id comes.
        me._state.phase = wire::CallPhase::Ended;
        me._state.reason = "hangup";
        return me.tran(&Abandoned);
    case Mute:
    case Video:
    case Upgrade:
    case SwitchCamera:
        return me.handled();  // nothing to send it for yet
    default:
        return me.super(&Live);
    }
}

CallFlow::Ret CallFlow::Incoming(CallFlow &me, const CallEvent &e)
{
    const std::string &id = me._state.callId;
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.showScreen();
        return me.handled();
    case Answer:
        me._ports.acceptCall(id);
        if (me._state.video)
            me._ports.setVideo(id, true);  // a video call is answered with our camera on
        return me.tran(&Answering);
    case Reply:
        me._ports.sendText(me._state.jid, e.text);
        me._ports.rejectCall(id);
        return me.tran(&Declining);
    case Decline:
        me._ports.rejectCall(id);
        return me.tran(&Declining);
    default:
        return me.super(&Live);
    }
}

// Answering and Declining: a command is out; the same phase again is no answer.
CallFlow::Ret CallFlow::Answering(CallFlow &me, const CallEvent &e)
{
    switch (e.sig)
    {
    case Core:
        if (e.state.phase != wire::CallPhase::Ringing || !me.sameCall(e))
            return me.super(&Incoming);
        me._state = e.state;
        return me.handled();
    case Answer:
    case Decline:
    case Reply:
    case Hangup:
        return me.handled();
    default:
        return me.super(&Incoming);
    }
}

CallFlow::Ret CallFlow::Declining(CallFlow &me, const CallEvent &e)
{
    return Answering(me, e);  // the same wait
}

CallFlow::Ret CallFlow::Outgoing(CallFlow &me, const CallEvent &e)
{
    (void) e;
    return me.super(&Live);
}

CallFlow::Ret CallFlow::Connected(CallFlow &me, const CallEvent &e)
{
    (void) e;
    return me.super(&Live);
}

CallFlow::Ret CallFlow::Voice(CallFlow &me, const CallEvent &e)
{
    (void) e;
    return me.super(&Connected);
}

CallFlow::Ret CallFlow::Visual(CallFlow &me, const CallEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        // A call with video goes to the speaker once, when it connects
        // (2.16's rule), and the speaker takes the screen-off away.
        if (me._ports.setSpeaker(true))
        {
            me._speakerOn = true;
            me._ports.screenOffAtEar(false);
        }
        return me.handled();
    default:
        return me.super(&Connected);
    }
}

CallFlow::Ret CallFlow::Hanging(CallFlow &me, const CallEvent &e)
{
    switch (e.sig)
    {
    case Core:
        if (e.state.phase == wire::CallPhase::Ended || !me.sameCall(e))
            return me.super(&Live);
        me._state = e.state;
        return me.handled();
    case Answer:
    case Decline:
    case Reply:
    case Hangup:
        return me.handled();
    default:
        return me.super(&Live);
    }
}

CallFlow::Ret CallFlow::Ended(CallFlow &me, const CallEvent &e)
{
    switch (e.sig)
    {
    case Place:
        return me.placeNew(e);
    default:
        return me.super(&Root);
    }
}

CallFlow::Ret CallFlow::Abandoned(CallFlow &me, const CallEvent &e)
{
    switch (e.sig)
    {
    case Core:
        if (e.state.incoming)
            return me.super(&Ended);  // someone else's call: shown as any
        // Ours, hung up before its id came: ended in the core now; the screen
        // already says so.
        if (e.state.phase != wire::CallPhase::Ended)
            me._ports.endCall(e.state.callId);
        return me.tran(&Ended);
    case PlaceFailed:
        return me.tran(&Ended);  // the core never had it: nothing to end there
    default:
        return me.super(&Ended);
    }
}

}} // namespace sup::data
