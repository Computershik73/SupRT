#pragma once

// The in-app banner over time (Views/InAppBanner, its header has the look) as
// a state machine (Data/hsm.h), host-tested in tst_bannerflow. It was two
// timers (5 s on screen, 2.5 s without a move ends a drag), _tapped, and a
// "done" callback per storyboard that a drag's start had to drop by hand.
//
// Root          Close (a new banner, the app suspended, the call's banner
// │             no longer wanted) -> Closed
// ├─ Up         a tap -> Opening (the call's banner: its screen back); a
// │  │          drag -> Dragging
// │  ├─ Waiting     entry: 5 s, then -> TimingOut (not the call's banner,
// │  │  │           which stays)
// │  │  └─ Restoring    a drag let go short: back in place
// │  ├─ TimingOut   it goes up and fades -> Closed
// │  └─ Dismissing  swiped away -> Closed
// ├─ Dragging   the finger moves it (the page's); 2.5 s without a move ends
// │             it as a release would. Let go: flicked, or past a third ->
// │             Dismissing; else Restoring
// ├─ Opening    tapped: it goes as on its timeout, then the chat opens
// └─ Closed     entry: the popup gone (then the chat, if tapped)
//
// Plain C++11, no WinRT. UI thread.

#include "Data/hsm.h"

namespace sup { namespace data {

// The storyboards of InAppBanner.xaml.
enum class BannerBoard { Appear = 0, TimeoutDismiss = 1, UserDismiss = 2, UserRestore = 3 };

// What the banner does (InAppBanner).
class BannerPorts
{
public:
    virtual ~BannerPorts() {}
    virtual void play(BannerBoard board) = 0;  // done(board) follows at its end
    virtual void grab() = 0;                   // a drag begins: the board under way stops, opaque again
    virtual double share() = 0;                // how far the drag took it: of the width, or of the height upwards
    virtual void restored() = 0;               // back in place: no shift, opaque, no way picked
    virtual void close() = 0;                  // the popup gone
    virtual void openChat() = 0;               // tapped: its chat, over the main page
    virtual void openCall() = 0;               // the call's banner tapped: the call screen back
};

struct BannerEvent
{
    int sig;
    int board;        // Done
    double velocity;  // Release: DIP/s along the way it goes
    BannerEvent() : sig(0), board(0), velocity(0) {}
    explicit BannerEvent(int s) : sig(s), board(0), velocity(0) {}
};

class BannerFlow : public sup::hsm::Machine<BannerFlow, BannerEvent>
{
public:
    enum Sig { Tap, Drag, Move, Release, Lost, TimeOut, Done, Close };
    static const int kTimeoutMs = 5000;   // InAppToast.timeoutInSeconds
    static const int kDragLostMs = 2500;

    // staying: the call's banner - no timeout, no swipe.
    BannerFlow(BannerPorts &ports, bool staying);

    void tap() { dispatch(BannerEvent(Tap)); }
    void drag() { dispatch(BannerEvent(Drag)); }
    void move() { dispatch(BannerEvent(Move)); }
    void release(double velocity);
    void done(BannerBoard board);
    void close() { dispatch(BannerEvent(Close)); }

    bool closed() const { return in(&Closed); }

    static Ret Root(BannerFlow &me, const BannerEvent &e);
    static Ret Up(BannerFlow &me, const BannerEvent &e);
    static Ret Waiting(BannerFlow &me, const BannerEvent &e);
    static Ret Restoring(BannerFlow &me, const BannerEvent &e);
    static Ret TimingOut(BannerFlow &me, const BannerEvent &e);
    static Ret Dismissing(BannerFlow &me, const BannerEvent &e);
    static Ret Dragging(BannerFlow &me, const BannerEvent &e);
    static Ret Opening(BannerFlow &me, const BannerEvent &e);
    static Ret Closed(BannerFlow &me, const BannerEvent &e);

private:
    Ret letGo(double velocity);  // InAppNotificationPanel.HandleDragCompleted

    BannerPorts &_ports;
    bool _staying;
    bool _open;   // tapped: the chat opens once it is gone
    int _moves;   // the drag's timers still to come: it is lost with the last
};

}} // namespace sup::data
