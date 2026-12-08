#pragma once

// The media viewer over time (Pages/ChatMediaPage; spec
// 2026-11-27-state-machine-design.md): the page's modes as a state machine
// (Data/hsm.h), host-tested in tst_viewerflow. They were flags - _landing,
// _leaving, _chrome - and a timer the page stopped and started from seven
// places (Linger), each checking the flags again.
//
// Root          Leave (Back, a drag or a pinch that closes, a story's end)
// │             -> Leaving
// ├─ Arriving   came by the frame's transition: the chrome once the page is
// │             there (Loaded: its bar after the frame's Navigated, where
// │             Controls/BarRoom looks)
// ├─ Landing    came by a flight: it waits over the page for the page's own
// │             picture, then fades out over it (landed)
// ├─ Shown
// │  ├─ Bars    entry: the chrome; after 3 s -> NoBars, unless held (a video's
// │  │          play or a download is what it offers, the bar's menu is open,
// │  │          the delete question is up). Keep: 3 s more. A tap or a drag
// │  │          -> NoBars
// │  └─ NoBars  entry: the chrome gone. A tap -> Bars
// └─ Leaving    entry: the page goes (the flight home, or the frame's way);
//               nothing else is heard
//
// The flight itself (Overlay's panel, across the navigation) stays the page's
// helpers: it outlives this machine's page on both ends.
//
// Plain C++11, no WinRT. UI thread.

#include "Data/hsm.h"

namespace sup { namespace data {

// What the viewer does (ChatMediaPage).
class ViewerPorts
{
public:
    virtual ~ViewerPorts() {}
    virtual void chrome(bool shown) = 0;  // the chrome in from its edges, or out
    virtual void landed() = 0;            // the page's picture shows, the flight fades out over it
    virtual void leave() = 0;             // the page goes
};

struct ViewerEvent
{
    int sig;
    bool on;  // Keep: held
    ViewerEvent() : sig(0), on(false) {}
    explicit ViewerEvent(int s, bool o = false) : sig(s), on(o) {}
};

class ViewerFlow : public sup::hsm::Machine<ViewerFlow, ViewerEvent>
{
public:
    enum Sig { Arrived, Pictured, Tap, Drag, Keep, Hide, Leave };
    static const int kChromeMs = 3000;

    // landing: came by a flight, which waits for the page's picture.
    ViewerFlow(ViewerPorts &ports, bool landing);

    void arrived() { dispatch(ViewerEvent(Arrived)); }
    void pictured() { dispatch(ViewerEvent(Pictured)); }  // the page shown has its picture
    void tap() { dispatch(ViewerEvent(Tap)); }
    void drag() { dispatch(ViewerEvent(Drag)); }
    // Something was done or changed: the chrome stays 3 s more; held: for as
    // long as that holds.
    void keep(bool held) { dispatch(ViewerEvent(Keep, held)); }
    void leave() { dispatch(ViewerEvent(Leave)); }

    bool shown() const { return in(&Shown); }
    bool landing() const { return in(&Landing); }
    bool leaving() const { return in(&Leaving); }

    static Ret Root(ViewerFlow &me, const ViewerEvent &e);
    static Ret Arriving(ViewerFlow &me, const ViewerEvent &e);
    static Ret Landing(ViewerFlow &me, const ViewerEvent &e);
    static Ret Shown(ViewerFlow &me, const ViewerEvent &e);
    static Ret Bars(ViewerFlow &me, const ViewerEvent &e);
    static Ret NoBars(ViewerFlow &me, const ViewerEvent &e);
    static Ret Leaving(ViewerFlow &me, const ViewerEvent &e);

private:
    ViewerPorts &_ports;
    bool _held;
};

}} // namespace sup::data
