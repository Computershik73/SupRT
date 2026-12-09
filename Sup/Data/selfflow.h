#pragma once

// Our own camera's window over a video call (CallScreenPage) as a state
// machine (Data/hsm.h), host-tested in tst_selfflow. Where it may stand and
// how it glides are Data/selfwindow's arithmetic; when it is put, glides,
// stops or follows the finger is this. It was a page's flags and calls - a
// glide begun from every SizeChanged and from ShowControls, stopped by the
// next one in the same tick - and the window flickered between the finger's
// place and the side it had held (2026-11-18, 2026-12-09).
//
// Root           Reset (a new call): held to its first corner again.
// │              Hide -> Hidden
// ├─ Hidden      no video of ours: a change of the room puts it at once.
// │              Show -> Resting, put in its place
// ├─ Resting     in its place. Room: put there, or glided if it is shown
// │              and motion is on - only when the place changed. Press -> Dragging
// ├─ Gliding     entry: the glide (the page's board) from where it is to its
// │              place, at the throw's speed; Settled once it is there.
// │              exit: the board stopped, the window put where the glide has
// │              carried it (its own clock), not at the board's end.
// │              Room: the same place does nothing; another place glides there
// │              from here (left and entered again). Press -> Dragging
// └─ Dragging    entry / exit: the controls held / let go (ScreenFlow's drag).
//                Move: the finger's way, kept inside the room. Release: held
//                to the side nearest where the throw would carry it, glided
//                there at its speed. A change of the room waits for the release.
//
// Plain C++11, no WinRT. UI thread.

#include "Data/hsm.h"
#include "Data/selfwindow.h"

namespace sup { namespace data {

// What the window does (CallScreenPage).
class SelfPorts
{
public:
    virtual ~SelfPorts() {}
    virtual bool room(SelfRoom *r) = 0;            // false: the page is not laid out yet
    virtual void put(double x, double y) = 0;      // the window there, now
    virtual void glide(const SelfGlide &g) = 0;    // the board along g (its end set before Begin)
    virtual void stopGlide() = 0;                  // the board stopped; put() follows
    virtual double nowMs() = 0;
    virtual bool animated() = 0;                   // the phone's animations are on
    virtual void held(bool on) = 0;                // the controls stay while it is held
};

struct SelfEvent
{
    int sig;
    double x, y;   // Move: the finger's way; Release: its speed, px per ms
    bool animate;  // Room: glide to the new place (a new page size: put)
    SelfEvent() : sig(0), x(0), y(0), animate(false) {}
    explicit SelfEvent(int s, double px = 0, double py = 0) : sig(s), x(px), y(py), animate(false) {}
};

class SelfFlow : public sup::hsm::Machine<SelfFlow, SelfEvent>
{
public:
    enum Sig { Reset, Show, Hide, Room, Press, Move, Release, Settled };

    explicit SelfFlow(SelfPorts &ports);

    void reset() { dispatch(SelfEvent(Reset)); }
    void shown(bool on) { dispatch(SelfEvent(on ? Show : Hide)); }
    void room(bool animate);
    void press() { dispatch(SelfEvent(Press)); }
    void move(double dx, double dy) { dispatch(SelfEvent(Move, dx, dy)); }
    void release(double vx, double vy) { dispatch(SelfEvent(Release, vx, vy)); }

    bool dragging() const { return in(&Dragging); }
    bool gliding() const { return in(&Gliding); }
    // Where it stands (gliding: where it goes).
    double x() const { return _x; }
    double y() const { return _y; }

    static Ret Root(SelfFlow &me, const SelfEvent &e);
    static Ret Hidden(SelfFlow &me, const SelfEvent &e);
    static Ret Resting(SelfFlow &me, const SelfEvent &e);
    static Ret Gliding(SelfFlow &me, const SelfEvent &e);
    static Ret Dragging(SelfFlow &me, const SelfEvent &e);

private:
    // Its place in the room now, aiming at (ax, ay) on a free axis; false: no room yet.
    bool place(double ax, double ay, double *x, double *y);
    // Puts it at (x, y) at once.
    void putAt(double x, double y);
    // Where Gliding's entry takes it, at what speed. Not _glide itself: a
    // restart's exit still needs the old one to say where the window is.
    void aim(double x, double y, double vx, double vy);

    SelfPorts &_ports;
    SelfStick _stick;
    double _x, _y;      // where it stands, or (gliding) where it goes
    SelfGlide _glide;   // Gliding's way, begun at _start
    double _start;
    double _toX, _toY;  // where Gliding goes next (aim)
    double _vx, _vy;    // the throw it begins with
};

}} // namespace sup::data
