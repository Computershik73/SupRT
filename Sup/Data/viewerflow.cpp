#include "Data/viewerflow.h"

namespace sup { namespace data {

ViewerFlow::ViewerFlow(ViewerPorts &ports, bool landing)
    : Machine(landing ? &Landing : &Arriving), _ports(ports), _held(false)
{
    name(&Root, "Root");
    name(&Arriving, "Arriving");
    name(&Landing, "Landing");
    name(&Shown, "Shown");
    name(&Bars, "Bars");
    name(&NoBars, "NoBars");
    name(&Leaving, "Leaving");
}

ViewerFlow::Ret ViewerFlow::Root(ViewerFlow &me, const ViewerEvent &e)
{
    switch (e.sig)
    {
    case Keep:
        me._held = e.on;
        return me.handled();
    case Leave:
        return me.tran(&Leaving);
    default:
        return me.super(0);
    }
}

ViewerFlow::Ret ViewerFlow::Arriving(ViewerFlow &me, const ViewerEvent &e)
{
    switch (e.sig)
    {
    case Arrived:
        return me.tran(&Bars);
    default:
        return me.super(&Root);
    }
}

ViewerFlow::Ret ViewerFlow::Landing(ViewerFlow &me, const ViewerEvent &e)
{
    switch (e.sig)
    {
    case Pictured:
        me._ports.landed();
        return me.tran(&Bars);
    default:
        return me.super(&Root);  // Arrived: the flight shows the chrome, not the page's Loaded
    }
}

ViewerFlow::Ret ViewerFlow::Shown(ViewerFlow &me, const ViewerEvent &e)
{
    (void) e;
    return me.super(&Root);
}

ViewerFlow::Ret ViewerFlow::Bars(ViewerFlow &me, const ViewerEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.chrome(true);
        me.after(kChromeMs, Hide);
        return me.handled();
    case Hide:
        if (me._held)
            return me.handled();  // it goes 3 s after what holds it is over (Keep)
        return me.tran(&NoBars);
    case Keep:
        me._held = e.on;
        return me.tran(&Bars);  // again: 3 s from now
    case Tap:
    case Drag:
        return me.tran(&NoBars);
    default:
        return me.super(&Shown);
    }
}

ViewerFlow::Ret ViewerFlow::NoBars(ViewerFlow &me, const ViewerEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.chrome(false);
        return me.handled();
    case Tap:
        return me.tran(&Bars);
    default:
        return me.super(&Shown);
    }
}

ViewerFlow::Ret ViewerFlow::Leaving(ViewerFlow &me, const ViewerEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.leave();
        return me.handled();
    case sup::hsm::Empty:
        return me.super(&Root);
    default:
        return me.handled();  // going: once
    }
}

}} // namespace sup::data
