#pragma once

// The microphone of a chat's input (Views/ChatInputPanel, its header has the
// gestures) as a state machine (Data/hsm.h), host-tested in tst_micflow. It was
// flags - _pressed, _cancelled, _locked, _lockingPress - and two timers the
// panel started and stopped by hand, and a locked note once went at the
// release of the finger that locked it.
//
// Root           Cancel (the page goes): a recording is dropped -> Idle
// ├─ Idle        Press -> Pressing (not while the last note is still being
// │              written: the recorder is busy)
// ├─ Pressing    after 0.25 s -> Recording (2.16: a tap is no message).
// │              Release -> Hint, the microphone shaken
// ├─ Hint        entry: the box draws back over "hold to record"; 1.5 s after
// │  │           the last tap -> Idle; exit: the box back
// │  └─ HintPressing   Pressing's, the hint staying meanwhile
// └─ Recording   entry: the recording panel, the recorder; exit: the box back.
//    │           The recorder refused (a call has the microphone) -> Idle
//    ├─ Held     the finger follows: up past 60 -> Locked; left past 200:
//    │           dropped. Release: sent
//    └─ Locked   entry: the ring filled, the microphone "send"
//       ├─ LockFinger    the finger that locked: its moves and its release
//       │                do nothing
//       ├─ Free          Press -> Pressed
//       └─ Pressed       left past 200: dropped. Release: a tap sends, a
//                        slide short of 200 goes back
//
// Plain C++11, no WinRT. UI thread.

#include "Data/hsm.h"

namespace sup { namespace data {

// What the microphone does (ChatInputPanel).
class MicPorts
{
public:
    virtual ~MicPorts() {}
    virtual bool recorderBusy() = 0;            // the last note is still being written
    virtual void shake() = 0;                   // a tap: the microphone shaken, a buzz
    virtual void hint(bool on) = 0;             // the box drawn back over "hold to record", and back
    virtual void recording(bool on) = 0;        // the recording panel (and its clock), or the box
    virtual void startRecorder() = 0;           // a buzz, then recordStarted() follows
    virtual void stopRecorder(bool send) = 0;   // send: a buzz, VoiceReady follows
    virtual void followLock(double up) = 0;     // the ring follows the finger up, 0..kLock
    virtual void followSlide(double left) = 0;  // the microphone and its words go left, 0..kCancel
    virtual void lock() = 0;                    // locked: the ring filled, "send"
};

struct MicEvent
{
    int sig;
    double x, y;  // Press, Move: the finger in the panel
    bool ok;      // Started
    MicEvent() : sig(0), x(0), y(0), ok(false) {}
    explicit MicEvent(int s, double px = 0, double py = 0) : sig(s), x(px), y(py), ok(false) {}
};

class MicFlow : public sup::hsm::Machine<MicFlow, MicEvent>
{
public:
    enum Sig { Press, Move, Release, Started, Cancel, Begin, HintEnd, Again };
    static const int kHoldMs = 250;
    static const int kHintMs = 1500;
    static const int kLock = 60;       // the way up that locks
    static const int kCancel = 200;    // the way left that drops it
    static const int kTapSlack = 12;   // locked: a release this near is a tap (sends)

    explicit MicFlow(MicPorts &ports);

    // true: the microphone takes the finger (the panel captures it).
    bool press(double x, double y);
    void move(double x, double y) { dispatch(MicEvent(Move, x, y)); }
    void release() { dispatch(MicEvent(Release)); }  // let go, or the pointer lost
    void started(bool ok);
    void cancel() { dispatch(MicEvent(Cancel)); }

    bool recording() const { return in(&Recording); }
    bool locked() const { return in(&Locked); }

    static Ret Root(MicFlow &me, const MicEvent &e);
    static Ret Idle(MicFlow &me, const MicEvent &e);
    static Ret Pressing(MicFlow &me, const MicEvent &e);
    static Ret Hint(MicFlow &me, const MicEvent &e);
    static Ret HintPressing(MicFlow &me, const MicEvent &e);
    static Ret Recording(MicFlow &me, const MicEvent &e);
    static Ret Held(MicFlow &me, const MicEvent &e);
    static Ret Locked(MicFlow &me, const MicEvent &e);
    static Ret LockFinger(MicFlow &me, const MicEvent &e);
    static Ret Free(MicFlow &me, const MicEvent &e);
    static Ret Pressed(MicFlow &me, const MicEvent &e);

private:
    Ret holding(const MicEvent &e, State parent);  // Pressing and HintPressing
    double left(const MicEvent &e) const { return _x - e.x; }
    double up(const MicEvent &e) const { return _y - e.y; }

    MicPorts &_ports;
    double _x, _y;     // where the finger came down
    double _left;      // locked: how far left it went
    int _hints;        // the hint's timers still to come: it goes with the last
    bool _taken;       // the last Press was taken
};

}} // namespace sup::data
