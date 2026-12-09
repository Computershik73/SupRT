#include "Data/selfflow.h"

#include <algorithm>
#include <cmath>

namespace sup { namespace data {

namespace {

const double kMagnet = 70.4;      // near a side by this much: held to it
const double kThrowMs = 120;      // how far a throw carries the window: its speed for this long
const double kStiffness = 0.014;  // the glide's spring per ms: from rest it settles in about half a second

} // namespace

SelfFlow::SelfFlow(SelfPorts &ports)
    : Machine(&Hidden), _ports(ports), _stick(selfStart()), _x(0), _y(0), _glide(), _start(0),
      _toX(0), _toY(0), _vx(0), _vy(0)
{
    name(&Root, "Root");
    name(&Hidden, "Hidden");
    name(&Resting, "Resting");
    name(&Gliding, "Gliding");
    name(&Dragging, "Dragging");
}

void SelfFlow::room(bool animate)
{
    SelfEvent e(Room);
    e.animate = animate;
    dispatch(e);
}

bool SelfFlow::place(double ax, double ay, double *x, double *y)
{
    SelfRoom r;
    if (!_ports.room(&r))
        return false;
    selfPlace(_stick, ax, ay, r, x, y);
    return true;
}

void SelfFlow::aim(double x, double y, double vx, double vy)
{
    _toX = x;
    _toY = y;
    _vx = vx;
    _vy = vy;
}

void SelfFlow::putAt(double x, double y)
{
    _x = x;
    _y = y;
    _ports.put(x, y);
}

SelfFlow::Ret SelfFlow::Root(SelfFlow &me, const SelfEvent &e)
{
    switch (e.sig)
    {
    case Reset:
        me._stick = selfStart();  // every call starts in its corner
        me.post(SelfEvent(Room));
        return me.handled();
    case Hide:
        return me.tran(&Hidden);
    default:
        return me.super(0);
    }
}

SelfFlow::Ret SelfFlow::Hidden(SelfFlow &me, const SelfEvent &e)
{
    double x = 0, y = 0;
    switch (e.sig)
    {
    case Room:
        if (me.place(me._x, me._y, &x, &y))
            me.putAt(x, y);  // unseen: no glide
        return me.handled();
    case Show:
        if (me.place(me._x, me._y, &x, &y))
            me.putAt(x, y);
        return me.tran(&Resting);
    case Hide:
    case Press:
    case Move:
    case Release:
        return me.handled();
    default:
        return me.super(&Root);
    }
}

SelfFlow::Ret SelfFlow::Resting(SelfFlow &me, const SelfEvent &e)
{
    double x = 0, y = 0;
    switch (e.sig)
    {
    case Room:
        if (!me.place(me._x, me._y, &x, &y) || (x == me._x && y == me._y))
            return me.handled();  // no room yet, or the same place
        if (!e.animate || !me._ports.animated())
        {
            me.putAt(x, y);
            return me.handled();
        }
        me.aim(x, y, 0, 0);
        return me.tran(&Gliding);
    case Press:
        return me.tran(&Dragging);
    case Show:
        return me.handled();
    default:
        return me.super(&Root);
    }
}

SelfFlow::Ret SelfFlow::Gliding(SelfFlow &me, const SelfEvent &e)
{
    double x = 0, y = 0;
    switch (e.sig)
    {
    case sup::hsm::Entry:
        // From where it stands - a restart's exit has just put it where the
        // last glide had carried it - to the place aimed at.
        me._glide = selfGlide(me._x, me._y, me._toX, me._toY, me._vx, me._vy, kStiffness);
        me._x = me._toX;
        me._y = me._toY;
        me._start = me._ports.nowMs();
        me._ports.glide(me._glide);
        me.after(static_cast<int>(std::ceil(selfGlideEnd(me._glide))), Settled);
        return me.handled();
    case sup::hsm::Exit:
    {
        // Where the glide has carried it by its own clock: the board's end is
        // its base value, and a stopped board would show that.
        const double t = me._ports.nowMs() - me._start;
        if (t < selfGlideEnd(me._glide))
            selfGlideAt(me._glide, t, &x, &y);
        else
            x = me._glide.toX, y = me._glide.toY;
        me._ports.stopGlide();
        me.putAt(x, y);
        return me.handled();
    }
    case Settled:
        return me.tran(&Resting);
    case Room:
        if (!me.place(me._glide.toX, me._glide.toY, &x, &y) || (x == me._glide.toX && y == me._glide.toY))
            return me.handled();  // the same place: the glide goes on (not a second board)
        if (!e.animate || !me._ports.animated())
        {
            me.post(e);  // Resting puts it there, once exit has stopped the board
            return me.tran(&Resting);
        }
        me.aim(x, y, 0, 0);  // from rest: exit puts it where it is, entry glides on from there
        return me.tran(&Gliding);  // left and entered again
    case Press:
        return me.tran(&Dragging);
    case Show:
        return me.handled();
    default:
        return me.super(&Root);
    }
}

SelfFlow::Ret SelfFlow::Dragging(SelfFlow &me, const SelfEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.held(true);
        return me.handled();
    case sup::hsm::Exit:
        me._ports.held(false);
        return me.handled();
    case Move:
    {
        double x = me._x + e.x, y = me._y + e.y;
        SelfRoom r;
        if (me._ports.room(&r))
        {
            x = (std::max)(r.left, (std::min)(r.right, x));
            y = (std::max)(r.top, (std::min)(r.bottom, y));
        }
        me.putAt(x, y);
        return me.handled();
    }
    case Release:
    {
        // The throw decides, not only the place it was let go at (a snap from
        // there felt sharp: the user, 2026-11-18).
        SelfRoom r;
        if (!me._ports.room(&r))
            return me.tran(&Resting);
        const double ax = me._x + e.x * kThrowMs, ay = me._y + e.y * kThrowMs;
        me._stick = selfStick(ax, ay, r, kMagnet);
        double x = 0, y = 0;
        selfPlace(me._stick, ax, ay, r, &x, &y);
        if (x == me._x && y == me._y)
            return me.tran(&Resting);
        if (!me._ports.animated())
        {
            me.putAt(x, y);
            return me.tran(&Resting);
        }
        me.aim(x, y, e.x, e.y);
        return me.tran(&Gliding);
    }
    case Room:
    case Press:
    case Show:
        return me.handled();  // the room is taken at the release
    default:
        return me.super(&Root);
    }
}

}} // namespace sup::data
