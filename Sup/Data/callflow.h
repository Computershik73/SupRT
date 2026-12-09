#pragma once

// The app's one call over time (spec 2026-11-27-state-machine-design.md §5.1):
// CallService's decisions as a state machine (Data/hsm.h), apart from WinRT so
// the host tests cover them (tst_callflow). It used to be flags - _acting,
// _hangupWanted, _speakerAuto, _displayOn, _proximityOn - and the same checks
// opening every action; a hang-up before a failed start left _hangupWanted set
// and the next call's first state was taken for it.
//
// Root
// ├─ Idle                              no call yet
// ├─ Live          entry: the screen kept on, off at the ear; exit: both given back
// │  ├─ Dialling   ours, no id yet     Hangup -> Abandoned
// │  ├─ Incoming   entry: the call screen comes up
// │  │  ├─ Answering, Declining        one tap, one command: until the phase changes
// │  ├─ Outgoing   ours, the id known (Calling, or Ringing at the peer)
// │  ├─ Connected  Connecting / Active
// │  │  ├─ Voice
// │  │  └─ Visual  entry: the speaker (2.16: video on the speaker), once a call
// │  └─ Hanging    EndCall sent: taps ignored until Ended
// └─ Ended         stays until the next call ("ended" on the screen)
//    └─ Abandoned  hung up before the id: its first state ends it in the core
//
// The core's CallState (core()) is routed by Root: another call while ours is
// live is ignored; else it is the snapshot, and the machine goes to the state
// of its phase unless it is in it already. What follows from the snapshot
// alone - sound, camera, the peer's video, the screen's look - is derived
// (CallService::Apply, Data/callview), not a state.
//
// Plain C++11, no WinRT. UI thread.

#include <string>

#include "Data/hsm.h"
#include "wire/protocol.h"

namespace sup { namespace data {

// What the call does to the world (CallService: ControlClient, CallAudio,
// CallVideo, the phone).
class CallPorts
{
public:
    virtual ~CallPorts() {}
    // The core's refusal comes back as CallFlow::placeFailed.
    virtual void startCall(const std::string &jid, bool video) = 0;
    virtual void acceptCall(const std::string &callId) = 0;
    virtual void rejectCall(const std::string &callId) = 0;
    virtual void endCall(const std::string &callId) = 0;
    virtual void setMuted(const std::string &callId, bool muted) = 0;
    virtual void setVideo(const std::string &callId, bool on) = 0;
    virtual void answerUpgrade(const std::string &callId, bool accept) = 0;
    virtual void switchCamera(const std::string &callId) = 0;
    virtual void sendText(const std::string &jid, const std::string &text) = 0;
    virtual bool setSpeaker(bool on) = 0;  // false: the phone refused
    virtual void keepScreen(bool on) = 0;
    virtual void screenOffAtEar(bool on) = 0;
    virtual void showScreen() = 0;
};

struct CallEvent
{
    int sig;
    sup::wire::CallState state;
    std::string text;  // a jid or a text reply
    bool on;
    CallEvent() : sig(0), on(false) {}
    explicit CallEvent(int s) : sig(s), on(false) {}
};

class CallFlow : public sup::hsm::Machine<CallFlow, CallEvent>
{
public:
    enum Sig { Core, Place, PlaceFailed, Answer, Decline, Reply, Hangup, Mute, Speaker, Video, Upgrade, SwitchCamera };

    explicit CallFlow(CallPorts &ports);

    void core(const sup::wire::CallState &s);
    // A call to jid; ignored while one is live.
    void place(const std::string &jid, bool video);
    void placeFailed(const std::string &jid);
    void answer() { dispatch(CallEvent(Answer)); }
    void decline() { dispatch(CallEvent(Decline)); }
    // 2.16's text reply: the text to the caller, then declined.
    void replyWithText(const std::string &text);
    void hangup() { dispatch(CallEvent(Hangup)); }
    void setMuted(bool muted) { dispatch(Flag(Mute, muted)); }
    void setSpeaker(bool on) { dispatch(Flag(Speaker, on)); }
    void setVideo(bool on) { dispatch(Flag(Video, on)); }
    void answerUpgrade(bool accept) { dispatch(Flag(Upgrade, accept)); }
    void switchCamera() { dispatch(CallEvent(SwitchCamera)); }

    // The call shown: nullptr before the first; an Ended one stays.
    const sup::wire::CallState *current() const { return _has ? &_state : nullptr; }
    bool live() const { return in(&Live); }
    bool speaker() const { return _speakerOn; }

    static Ret Root(CallFlow &me, const CallEvent &e);
    static Ret Idle(CallFlow &me, const CallEvent &e);
    static Ret Live(CallFlow &me, const CallEvent &e);
    static Ret Dialling(CallFlow &me, const CallEvent &e);
    static Ret Incoming(CallFlow &me, const CallEvent &e);
    static Ret Answering(CallFlow &me, const CallEvent &e);
    static Ret Declining(CallFlow &me, const CallEvent &e);
    static Ret Outgoing(CallFlow &me, const CallEvent &e);
    static Ret Connected(CallFlow &me, const CallEvent &e);
    static Ret Voice(CallFlow &me, const CallEvent &e);
    static Ret Visual(CallFlow &me, const CallEvent &e);
    static Ret Hanging(CallFlow &me, const CallEvent &e);
    static Ret Ended(CallFlow &me, const CallEvent &e);
    static Ret Abandoned(CallFlow &me, const CallEvent &e);

private:
    static CallEvent Flag(int sig, bool on)
    {
        CallEvent e(sig);
        e.on = on;
        return e;
    }
    State stateOf(const sup::wire::CallState &s) const;
    Ret placeNew(const CallEvent &e);
    // A state of our call in the phase it is in: kept, nothing to change.
    bool sameCall(const CallEvent &e) const { return e.state.callId == _state.callId; }

    CallPorts &_ports;
    bool _has;
    sup::wire::CallState _state;
    bool _speakerOn;
};

}} // namespace sup::data
