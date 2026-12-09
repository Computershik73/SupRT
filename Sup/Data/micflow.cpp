#include "Data/micflow.h"

namespace sup { namespace data {

MicFlow::MicFlow(MicPorts &ports)
    : Machine(&Idle), _ports(ports), _x(0), _y(0), _left(0), _hints(0), _taken(false)
{
    name(&Root, "Root");
    name(&Idle, "Idle");
    name(&Pressing, "Pressing");
    name(&Hint, "Hint");
    name(&HintPressing, "HintPressing");
    name(&Recording, "Recording");
    name(&Held, "Held");
    name(&Locked, "Locked");
    name(&LockFinger, "LockFinger");
    name(&Free, "Free");
    name(&Pressed, "Pressed");
}

bool MicFlow::press(double x, double y)
{
    _taken = false;
    dispatch(MicEvent(Press, x, y));
    return _taken;
}

void MicFlow::started(bool ok)
{
    MicEvent e(Started);
    e.ok = ok;
    dispatch(e);
}

MicFlow::Ret MicFlow::Root(MicFlow &me, const MicEvent &e)
{
    switch (e.sig)
    {
    case Cancel:
        return me.tran(&Idle);
    default:
        return me.super(0);
    }
}

MicFlow::Ret MicFlow::Idle(MicFlow &me, const MicEvent &e)
{
    switch (e.sig)
    {
    case Press:
        if (me._ports.recorderBusy())
            return me.handled();  // the last note is still being written
        me._taken = true;
        me._x = e.x;
        me._y = e.y;
        return me.tran(&Pressing);
    default:
        return me.super(&Root);
    }
}

// The 0.25 s a press waits before it records.
MicFlow::Ret MicFlow::holding(const MicEvent &e, State parent)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        after(kHoldMs, Begin);
        return handled();
    case Begin:
        return tran(&Held);  // no initial transitions (Data/hsm.h): the leaf itself
    case Release:
        _ports.shake();
        post(MicEvent(Again));  // to the hint, once it is the state
        return tran(&Hint);
    default:
        return super(parent);
    }
}

MicFlow::Ret MicFlow::Pressing(MicFlow &me, const MicEvent &e)
{
    return me.holding(e, &Root);
}

MicFlow::Ret MicFlow::Hint(MicFlow &me, const MicEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._hints = 0;
        me._ports.hint(true);
        return me.handled();
    case sup::hsm::Exit:
        me._ports.hint(false);
        return me.handled();
    case Again:
        ++me._hints;
        me.after(kHintMs, HintEnd);  // 1.5 s more
        return me.handled();
    case HintEnd:
        if (--me._hints > 0)
            return me.handled();  // a later tap's still to come
        return me.tran(&Idle);
    case Press:
        if (me._ports.recorderBusy())
            return me.handled();
        me._taken = true;
        me._x = e.x;
        me._y = e.y;
        return me.tran(&HintPressing);
    default:
        return me.super(&Root);
    }
}

MicFlow::Ret MicFlow::HintPressing(MicFlow &me, const MicEvent &e)
{
    if (e.sig == HintEnd)
    {
        --me._hints;  // the hint stays while the finger is down; its release asks 1.5 s more
        return me.handled();
    }
    return me.holding(e, &Hint);
}

MicFlow::Ret MicFlow::Recording(MicFlow &me, const MicEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.recording(true);
        me._ports.startRecorder();
        return me.handled();
    case sup::hsm::Exit:
        me._ports.recording(false);
        return me.handled();
    case Started:
        if (e.ok)
            return me.handled();
        return me.tran(&Idle);  // the microphone is taken (a call), or not allowed
    case Cancel:
        me._ports.stopRecorder(false);
        return me.tran(&Idle);
    case Press:
        return me.handled();  // another finger
    default:
        return me.super(&Root);
    }
}

MicFlow::Ret MicFlow::Held(MicFlow &me, const MicEvent &e)
{
    switch (e.sig)
    {
    case Move:
    {
        const double left = me.left(e), up = me.up(e);
        if (up > kLock && up > left)
            return me.tran(&LockFinger);
        me._ports.followLock(up > 0 ? (up < kLock ? up : kLock) : 0);
        if (left > kCancel)
        {
            me._ports.stopRecorder(false);
            return me.tran(&Idle);
        }
        me._ports.followSlide(left > 0 ? left : 0);
        return me.handled();
    }
    case Release:
        me._ports.stopRecorder(true);
        return me.tran(&Idle);
    default:
        return me.super(&Recording);
    }
}

MicFlow::Ret MicFlow::Locked(MicFlow &me, const MicEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.lock();
        return me.handled();
    default:
        return me.super(&Recording);
    }
}

MicFlow::Ret MicFlow::LockFinger(MicFlow &me, const MicEvent &e)
{
    switch (e.sig)
    {
    case Move:
        return me.handled();  // the finger that locked is done
    case Release:
        return me.tran(&Free);  // it records on
    default:
        return me.super(&Locked);
    }
}

MicFlow::Ret MicFlow::Free(MicFlow &me, const MicEvent &e)
{
    switch (e.sig)
    {
    case Press:
        me._taken = true;
        me._x = e.x;
        me._y = e.y;
        me._left = 0;
        return me.tran(&Pressed);
    default:
        return me.super(&Locked);
    }
}

MicFlow::Ret MicFlow::Pressed(MicFlow &me, const MicEvent &e)
{
    switch (e.sig)
    {
    case Move:
    {
        const double left = me.left(e);
        if (left > kCancel)
        {
            me._ports.stopRecorder(false);
            return me.tran(&Idle);
        }
        me._left = left > 0 ? left : 0;
        me._ports.followSlide(me._left);
        return me.handled();
    }
    case Release:
        if (me._left < kTapSlack)
        {
            me._ports.stopRecorder(true);  // "send" tapped
            return me.tran(&Idle);
        }
        me._ports.followSlide(0);  // slid short of dropping it: back it goes
        return me.tran(&Free);
    default:
        return me.super(&Locked);
    }
}

}} // namespace sup::data
