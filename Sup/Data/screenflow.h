#pragma once

// The call screen over time (spec 2026-11-27-state-machine-design.md §5.3):
// CallScreenPage's modes as a state machine (Data/hsm.h), host-tested in
// tst_screenflow. They were flags - _ended, _ringing, _videoMode, _barsShown,
// _leaving - and two timers the page started and stopped by hand.
//
// Root          the call's face, routed from each Sync
// ├─ Live       Back: the call goes on, the page under comes back
// │  ├─ Ringing entry: the ring and the vibration; exit: quiet. Back: nothing
// │  ├─ Voice
// │  └─ Video   the peer's picture shows; exit: the controls shown
// │     ├─ Bars    entry: the controls; after 3 s -> NoBars (not while our
// │     │          camera's window is dragged). A tap -> NoBars
// │     └─ NoBars  a tap, a tile or a drag -> Bars
// └─ Ended      entry: the tiles quiet, the end tone; after 2 s -> Leaving.
//    │          exit (a new call came first): the tiles back. Back -> Leaving
//    └─ Leaving entry: the page slides down and goes
//
// Plain C++11, no WinRT. UI thread.

#include "Data/callview.h"
#include "Data/hsm.h"

namespace sup { namespace data {

// What the screen does (CallScreenPage).
class ScreenPorts
{
public:
    virtual ~ScreenPorts() {}
    virtual void ring(bool on) = 0;
    virtual void showBars(bool show) = 0;
    // true: the call ended - the tiles quiet, the picker gone, the end tone;
    // false: a new call came while it showed the end - the tiles back.
    virtual void endLook(bool ended) = 0;
    virtual void leave() = 0;      // slides down, then the frame goes back
    virtual void backUnder() = 0;  // the page under the call comes back
};

struct ScreenEvent
{
    int sig;
    CallScreen screen;
    bool on;  // Sync: the peer's picture shows; Drag: under a finger
    ScreenEvent() : sig(0), screen(CallScreen::InCall), on(false) {}
    explicit ScreenEvent(int s) : sig(s), screen(CallScreen::InCall), on(false) {}
};

class ScreenFlow : public sup::hsm::Machine<ScreenFlow, ScreenEvent>
{
public:
    enum Sig { Sync, Back, Tap, Keep, Drag, Hide, LeaveNow };
    static const int kBarsMs = 3000;
    static const int kEndedMs = 2000;

    explicit ScreenFlow(ScreenPorts &ports);

    // The call's face now (Data/callview) and whether the peer's picture shows.
    void sync(CallScreen screen, bool video);
    void back() { dispatch(ScreenEvent(Back)); }
    void tap() { dispatch(ScreenEvent(Tap)); }
    // A tile tapped: the controls stay another 3 s.
    void keep() { dispatch(ScreenEvent(Keep)); }
    // Our camera's window taken or let go.
    void drag(bool on);

    bool barsShown() const { return !in(&NoBars); }
    bool ended() const { return in(&Ended); }
    bool dragging() const { return _dragging; }

    static Ret Root(ScreenFlow &me, const ScreenEvent &e);
    static Ret Live(ScreenFlow &me, const ScreenEvent &e);
    static Ret Ringing(ScreenFlow &me, const ScreenEvent &e);
    static Ret Voice(ScreenFlow &me, const ScreenEvent &e);
    static Ret Video(ScreenFlow &me, const ScreenEvent &e);
    static Ret Bars(ScreenFlow &me, const ScreenEvent &e);
    static Ret NoBars(ScreenFlow &me, const ScreenEvent &e);
    static Ret Ended(ScreenFlow &me, const ScreenEvent &e);
    static Ret Leaving(ScreenFlow &me, const ScreenEvent &e);

private:
    ScreenPorts &_ports;
    bool _dragging;
};

}} // namespace sup::data
