#include "Data/bannerflow.h"

namespace sup { namespace data {

namespace {

const double kDismissZone = 0.33;  // DimissZoneStart
const double kFlickSpeed = 300;    // SwipingSpeedThreshold, DIP/s

} // namespace

BannerFlow::BannerFlow(BannerPorts &ports, bool staying)
    : Machine(&Waiting), _ports(ports), _staying(staying), _open(false), _moves(0)
{
    name(&Root, "Root");
    name(&Up, "Up");
    name(&Waiting, "Waiting");
    name(&Restoring, "Restoring");
    name(&TimingOut, "TimingOut");
    name(&Dismissing, "Dismissing");
    name(&Dragging, "Dragging");
    name(&Opening, "Opening");
    name(&Closed, "Closed");
}

void BannerFlow::release(double velocity)
{
    BannerEvent e(Release);
    e.velocity = velocity;
    dispatch(e);
}

void BannerFlow::done(BannerBoard board)
{
    BannerEvent e(Done);
    e.board = int(board);
    dispatch(e);
}

BannerFlow::Ret BannerFlow::letGo(double velocity)
{
    const double share = _ports.share();
    if (velocity > kFlickSpeed || (velocity > -kFlickSpeed && share > kDismissZone))
        return tran(&Dismissing);
    return tran(&Restoring);
}

BannerFlow::Ret BannerFlow::Root(BannerFlow &me, const BannerEvent &e)
{
    switch (e.sig)
    {
    case Close:
        return me.tran(&Closed);
    default:
        return me.super(0);
    }
}

BannerFlow::Ret BannerFlow::Up(BannerFlow &me, const BannerEvent &e)
{
    switch (e.sig)
    {
    case Tap:
        if (me._staying)
        {
            me._ports.openCall();  // the screen coming takes this banner away
            return me.handled();
        }
        return me.tran(&Opening);
    case Drag:
        if (me._staying)
            return me.handled();  // no swipe
        return me.tran(&Dragging);
    default:
        return me.super(&Root);
    }
}

BannerFlow::Ret BannerFlow::Waiting(BannerFlow &me, const BannerEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        if (!me._staying)
            me.after(kTimeoutMs, TimeOut);
        return me.handled();
    case TimeOut:
        return me.tran(&TimingOut);
    default:
        return me.super(&Up);
    }
}

BannerFlow::Ret BannerFlow::Restoring(BannerFlow &me, const BannerEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.play(BannerBoard::UserRestore);
        return me.handled();
    case Done:
        if (e.board != int(BannerBoard::UserRestore))
            return me.handled();
        me._ports.restored();
        return me.tran(&Waiting);  // the 5 s run on from the drag's end
    default:
        return me.super(&Waiting);
    }
}

BannerFlow::Ret BannerFlow::TimingOut(BannerFlow &me, const BannerEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.play(BannerBoard::TimeoutDismiss);
        return me.handled();
    case Done:
        if (e.board != int(BannerBoard::TimeoutDismiss))
            return me.handled();
        return me.tran(&Closed);
    default:
        return me.super(&Up);
    }
}

BannerFlow::Ret BannerFlow::Dismissing(BannerFlow &me, const BannerEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.play(BannerBoard::UserDismiss);
        return me.handled();
    case Done:
        if (e.board != int(BannerBoard::UserDismiss))
            return me.handled();
        return me.tran(&Closed);
    default:
        return me.super(&Up);
    }
}

BannerFlow::Ret BannerFlow::Dragging(BannerFlow &me, const BannerEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.grab();
        me._moves = 1;
        me.after(kDragLostMs, Lost);
        return me.handled();
    case Move:
        ++me._moves;
        me.after(kDragLostMs, Lost);  // 2.5 s from the last move
        return me.handled();
    case Lost:
        if (--me._moves > 0)
            return me.handled();
        return me.letGo(0);
    case Release:
        return me.letGo(e.velocity);
    default:
        return me.super(&Root);  // a tap ends in the release, not here
    }
}

BannerFlow::Ret BannerFlow::Opening(BannerFlow &me, const BannerEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._open = true;
        me._ports.play(BannerBoard::TimeoutDismiss);
        return me.handled();
    case Done:
        if (e.board != int(BannerBoard::TimeoutDismiss))
            return me.handled();
        return me.tran(&Closed);
    default:
        return me.super(&Root);  // tapped: going, a drag no longer holds it
    }
}

BannerFlow::Ret BannerFlow::Closed(BannerFlow &me, const BannerEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.close();
        if (me._open)
            me._ports.openChat();
        return me.handled();
    case sup::hsm::Empty:
        return me.super(&Root);
    default:
        return me.handled();  // gone
    }
}

}} // namespace sup::data
