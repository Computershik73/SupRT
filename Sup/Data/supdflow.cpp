#include "Data/supdflow.h"

namespace sup { namespace data {

SupdFlow::SupdFlow(SupdPorts &ports)
    : Machine(&Idle), _ports(ports), _install(true), _leaving(false), _stopped(false), _manual(false),
      _changed(false), _ended(false), _ok(false), _problem(nullptr)
{
    name(&Root, "Root");
    name(&Idle, "Idle");
    name(&Choose, "Choose");
    name(&Installing, "Installing");
    name(&Piping, "Piping");
    name(&Running, "Running");
    name(&WaitingUp, "WaitingUp");
    name(&ByHand, "ByHand");
    name(&ManualWaiting, "ManualWaiting");
    name(&RollingBack, "RollingBack");
    name(&Removing, "Removing");
    name(&WaitingGone, "WaitingGone");
    name(&Unpiping, "Unpiping");
    name(&RemoveByHand, "RemoveByHand");
    name(&HandGone, "HandGone");
}

// Back to where nothing of supd is: removeScript when something may be
// there, then the app's own core.
SupdFlow::Ret SupdFlow::rollBack(const wchar_t *problem, bool changed)
{
    _problem = problem;
    _changed = changed;
    return tran(changed ? &Removing : &Unpiping);
}

SupdFlow::Ret SupdFlow::end(bool ok)
{
    _ended = true;
    _ok = ok;
    return tran(&Idle);
}

SupdFlow::Ret SupdFlow::Root(SupdFlow &me, const SupdEvent &e)
{
    switch (e.sig)
    {
    case Leave:
        me._leaving = true;  // what runs sees it when it answers
        return me.handled();
    default:
        return me.super(0);
    }
}

SupdFlow::Ret SupdFlow::Idle(SupdFlow &me, const SupdEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        if (me._ended)
        {
            me._ended = false;
            me._ports.finished(me._ok);
        }
        return me.handled();
    case Begin:
        me._install = e.ok;
        me._leaving = false;
        me._stopped = false;
        me._problem = nullptr;
        if (me._install)
            return me.tran(&Choose);
        return me.rollBack(nullptr, true);  // the removal is the rollback's, ending in done(true)
    case Leave:
        return me.handled();  // nothing runs
    default:
        return me.super(&Root);
    }
}

SupdFlow::Ret SupdFlow::Choose(SupdFlow &me, const SupdEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.show(SupdLook::Choose, L"SupBgInstallHint", me._problem);
        return me.handled();
    case Auto:
    case Manual:
        if (!me._ports.canInstall())
        {
            me._problem = L"SupBgCommandFailed";
            return me.tran(&Choose);  // shown again, with the problem
        }
        me._manual = e.sig == Manual;
        me._stopped = false;
        me._problem = nullptr;
        return me.tran(&Piping);
    case Leave:
        return me.end(false);
    default:
        return me.super(&Root);
    }
}

SupdFlow::Ret SupdFlow::Installing(SupdFlow &me, const SupdEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.show(SupdLook::Installing, nullptr, nullptr);
        return me.handled();
    case Leave:
        me._leaving = true;
        // fall through: and it stops
    case Stop:
        me._stopped = true;
        me._ports.stopRun();  // its answer rolls back (no run yet: Piped sees the flags)
        return me.handled();
    default:
        return me.super(&Root);
    }
}

SupdFlow::Ret SupdFlow::Piping(SupdFlow &me, const SupdEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.toPipe();
        return me.handled();
    case Piped:
        if (!e.ok || me._stopped || me._leaving)
            return me.rollBack(e.ok ? nullptr : L"SupBgNoDaemon", false);
        if (me._manual)
        {
            me._ports.byHand(false);
            return me.tran(&ByHand);
        }
        return me.tran(&Running);
    default:
        return me.super(&Installing);
    }
}

SupdFlow::Ret SupdFlow::Running(SupdFlow &me, const SupdEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.runInstall();
        return me.handled();
    case Ran:
        if (!e.ok || me._leaving)
            return me.rollBack(me._stopped ? nullptr : e.connected ? L"SupBgCommandFailed" : L"SupBgNoInjector", e.connected);
        return me.tran(&WaitingUp);
    default:
        return me.super(&Installing);
    }
}

SupdFlow::Ret SupdFlow::WaitingUp(SupdFlow &me, const SupdEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.show(SupdLook::Waiting, L"SupBgWaiting", nullptr);
        me._ports.waitUp();
        return me.handled();
    case Waited:
        if (e.ok && !me._leaving)
        {
            me._ports.background(true);
            return me.end(true);
        }
        return me.rollBack(me._leaving ? nullptr : L"SupBgNoDaemon", true);
    default:
        return me.super(&Root);
    }
}

SupdFlow::Ret SupdFlow::ByHand(SupdFlow &me, const SupdEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.show(SupdLook::ByHand, L"SupBgManualHint", me._problem);
        me._ports.showCommands();
        return me.handled();
    case Done:
        return me.tran(&ManualWaiting);
    case Leave:
        me._leaving = true;
        return me.rollBack(nullptr, me._ports.copied());  // nothing copied: nothing changed
    default:
        return me.super(&Root);
    }
}

SupdFlow::Ret SupdFlow::ManualWaiting(SupdFlow &me, const SupdEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.show(SupdLook::Waiting, L"SupBgWaiting", nullptr);
        me._ports.waitUp();
        return me.handled();
    case Waited:
        if (me._leaving)
            return me.rollBack(nullptr, true);
        if (e.ok)
        {
            me._ports.background(true);
            return me.end(true);
        }
        me._problem = L"SupBgNoDaemon";
        return me.tran(&ByHand);  // the commands as far as copied, and why
    default:
        return me.super(&Root);
    }
}

SupdFlow::Ret SupdFlow::RollingBack(SupdFlow &me, const SupdEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.show(SupdLook::RollingBack, me._changed ? L"SupBgRemoving" : nullptr, nullptr);
        return me.handled();
    default:
        return me.super(&Root);  // Leave: marked, the rollback goes on
    }
}

SupdFlow::Ret SupdFlow::Removing(SupdFlow &me, const SupdEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.runRemove();
        return me.handled();
    case Ran:
        if (!e.ok)
            return me.tran(&RemoveByHand);
        return me.tran(&WaitingGone);
    default:
        return me.super(&RollingBack);
    }
}

SupdFlow::Ret SupdFlow::WaitingGone(SupdFlow &me, const SupdEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.waitGone();
        return me.handled();
    case Waited:
        return me.tran(e.ok ? &Unpiping : &RemoveByHand);
    default:
        return me.super(&RollingBack);
    }
}

SupdFlow::Ret SupdFlow::Unpiping(SupdFlow &me, const SupdEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.toCore();
        return me.handled();
    case Cored:
        if (!e.ok)
            return me.tran(&RemoveByHand);  // a daemon came on the pipe after all
        if (!me._install)
        {
            me._ports.background(false);
            return me.end(true);
        }
        if (me._leaving)
            return me.end(false);
        return me.tran(&Choose);  // with the problem, if any
    default:
        return me.super(&RollingBack);
    }
}

SupdFlow::Ret SupdFlow::RemoveByHand(SupdFlow &me, const SupdEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.byHand(true);
        me._ports.show(SupdLook::RemoveByHand, nullptr, L"SupBgRemoveFailed");
        me._ports.showCommands();
        return me.handled();
    case Done:
        return me.tran(&HandGone);
    case Leave:
        me._leaving = true;
        if (me._install)
            return me.rollBack(me._problem, true);  // what the install left must go before the app's own core opens
        return me.end(false);  // the removal did not happen: the background stays on
    default:
        return me.super(&Root);
    }
}

SupdFlow::Ret SupdFlow::HandGone(SupdFlow &me, const SupdEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.show(SupdLook::Waiting, L"SupBgRemoving", nullptr);
        me._ports.waitGone();
        return me.handled();
    case Waited:
        if (e.ok)
            return me.tran(&Unpiping);
        if (me._leaving && !me._install)
            return me.end(false);
        return me.tran(&RemoveByHand);
    default:
        return me.super(&Root);
    }
}

}} // namespace sup::data
