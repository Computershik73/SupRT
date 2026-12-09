#include "Data/screenflow.h"

namespace sup { namespace data {

ScreenFlow::ScreenFlow(ScreenPorts &ports)
    : Machine(&Voice), _ports(ports), _dragging(false)
{
    name(&Root, "Root");
    name(&Live, "Live");
    name(&Ringing, "Ringing");
    name(&Voice, "Voice");
    name(&Video, "Video");
    name(&Bars, "Bars");
    name(&NoBars, "NoBars");
    name(&Ended, "Ended");
    name(&Leaving, "Leaving");
}

void ScreenFlow::sync(CallScreen screen, bool video)
{
    ScreenEvent e(Sync);
    e.screen = screen;
    e.on = video;
    dispatch(e);
}

void ScreenFlow::drag(bool on)
{
    ScreenEvent e(Drag);
    e.on = on;
    dispatch(e);
}

ScreenFlow::Ret ScreenFlow::Root(ScreenFlow &me, const ScreenEvent &e)
{
    switch (e.sig)
    {
    case Sync:
    {
        const State face = e.screen == CallScreen::Ended ? &Ended
            : e.screen == CallScreen::Incoming ? &Ringing
            : e.on ? &Video : &Voice;
        if (me.in(face))
            return me.handled();
        return me.tran(face == &Video ? &Bars : face);  // the video comes with its controls
    }
    case Drag:
        me._dragging = e.on;
        return me.handled();
    default:
        return me.super(0);
    }
}

ScreenFlow::Ret ScreenFlow::Live(ScreenFlow &me, const ScreenEvent &e)
{
    switch (e.sig)
    {
    case Back:
        me._ports.backUnder();  // 2.18: the call goes on, a banner leads back (InAppBanner)
        return me.handled();
    default:
        return me.super(&Root);
    }
}

ScreenFlow::Ret ScreenFlow::Ringing(ScreenFlow &me, const ScreenEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.ring(true);
        return me.handled();
    case sup::hsm::Exit:
        me._ports.ring(false);
        return me.handled();
    case Back:
        return me.handled();  // a ringing call keeps the page
    default:
        return me.super(&Live);
    }
}

ScreenFlow::Ret ScreenFlow::Voice(ScreenFlow &me, const ScreenEvent &e)
{
    (void) e;
    return me.super(&Live);
}

ScreenFlow::Ret ScreenFlow::Video(ScreenFlow &me, const ScreenEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Exit:
        me._ports.showBars(true);  // out of the video they always show
        return me.handled();
    case Keep:
        return me.tran(&Bars);  // shown, and another 3 s
    case Drag:
        me._dragging = e.on;
        return me.tran(&Bars);
    default:
        return me.super(&Live);
    }
}

ScreenFlow::Ret ScreenFlow::Bars(ScreenFlow &me, const ScreenEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.showBars(true);
        me.after(kBarsMs, Hide);
        return me.handled();
    case Hide:
        if (me._dragging)
            return me.handled();  // they go 3 s after it is let go
        return me.tran(&NoBars);
    case Tap:
        return me.tran(&NoBars);
    default:
        return me.super(&Video);
    }
}

ScreenFlow::Ret ScreenFlow::NoBars(ScreenFlow &me, const ScreenEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.showBars(false);
        return me.handled();
    case Tap:
        return me.tran(&Bars);
    default:
        return me.super(&Video);
    }
}

ScreenFlow::Ret ScreenFlow::Ended(ScreenFlow &me, const ScreenEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.endLook(true);
        me.after(kEndedMs, LeaveNow);
        return me.handled();
    case sup::hsm::Exit:
        me._ports.endLook(false);
        return me.handled();
    case LeaveNow:
    case Back:
        return me.tran(&Leaving);
    default:
        return me.super(&Root);
    }
}

ScreenFlow::Ret ScreenFlow::Leaving(ScreenFlow &me, const ScreenEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.leave();
        return me.handled();
    case Sync:
    case Back:
    case LeaveNow:
        return me.handled();  // going: nothing holds it now
    default:
        return me.super(&Ended);
    }
}

}} // namespace sup::data
