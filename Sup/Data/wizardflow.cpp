#include "Data/wizardflow.h"

namespace sup { namespace data {

WizardFlow::WizardFlow(WizardPorts &ports)
    : Machine(&Intro), _ports(ports), _step(int(SetupStep::Language)), _resume(0), _taken(false)
{
    name(&Root, "Root");
    name(&Intro, "Intro");
    name(&Checking, "Checking");
    name(&Shown, "Shown");
    name(&Online, "Online");
    name(&Ready, "Ready");
    name(&Sliding, "Sliding");
    name(&Offline, "Offline");
    name(&Rechecking, "Rechecking");
    name(&Finishing, "Finishing");
}

bool WizardFlow::back()
{
    _taken = false;
    dispatch(WizardEvent(Back));
    return _taken;
}

// Where Back goes from the step shown, supd's install included (its own way
// back: the rollback).
bool WizardFlow::backTaken() const
{
    return _step == int(SetupStep::BackgroundInstall) || backTarget(SetupStep(_step), false) >= 0;
}

WizardFlow::Ret WizardFlow::slideTo(int step)
{
    if (step == _step)
        return handled();
    const int from = _step;
    _step = step;
    _ports.slide(from, step);
    if (step == int(SetupStep::Qr) || step == int(SetupStep::Phone))
        _ports.enterLogin();
    else if (step == int(SetupStep::Notifications))
        _ports.probeInjector();
    return tran(&Sliding);
}

WizardFlow::Ret WizardFlow::Root(WizardFlow &me, const WizardEvent &e)
{
    switch (e.sig)
    {
    case Signed:
        return me.tran(&Finishing);
    default:
        return me.super(0);
    }
}

WizardFlow::Ret WizardFlow::Intro(WizardFlow &me, const WizardEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.intro();
        me.after(kIntroMs, Check);
        return me.handled();
    case Check:
        return me.tran(&Checking);
    default:
        return me.super(&Root);
    }
}

WizardFlow::Ret WizardFlow::Checking(WizardFlow &me, const WizardEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.spinner(true);
        me.after(kCheckMs, Checked);
        return me.handled();
    case Checked:
    {
        const bool up = me._ports.online();
        me._ports.spinner(false);
        if (!up)
        {
            me._resume = me._step;
            me._step = kOffline;
        }
        me._ports.reveal(up, me._step);
        if (up && (me._step == int(SetupStep::Qr) || me._step == int(SetupStep::Phone)))
            me._ports.enterLogin();
        return me.tran(up ? &Ready : &Offline);
    }
    default:
        return me.super(&Root);
    }
}

WizardFlow::Ret WizardFlow::Shown(WizardFlow &me, const WizardEvent &e)
{
    (void) e;
    return me.super(&Root);
}

WizardFlow::Ret WizardFlow::Online(WizardFlow &me, const WizardEvent &e)
{
    switch (e.sig)
    {
    case Down:
        if (me._step == int(SetupStep::BackgroundInstall))
            return me.handled();  // the install goes on offline (the header)
        me._resume = me._step;
        me._ports.palette(false);
        me._step = kOffline;
        me._ports.slide(me._resume, kOffline);
        return me.tran(&Offline);
    default:
        return me.super(&Shown);
    }
}

WizardFlow::Ret WizardFlow::Ready(WizardFlow &me, const WizardEvent &e)
{
    switch (e.sig)
    {
    case Next:
        if (me._step != int(SetupStep::Language))
            return me.handled();
        me._ports.saveLanguage();
        return me.slideTo(int(SetupStep::Notifications));  // the preferences are done once it is chosen
    case Go:
        return me.slideTo(e.step);
    case BgEnable:
    {
        const Ret r = me.slideTo(int(SetupStep::BackgroundInstall));
        me._ports.beginBackground();
        return r;
    }
    case BgSkip:
        me._ports.skipBackground();
        return me.slideTo(int(SetupStep::Signin));
    case Background:
        if (e.step != 0)
        {
            me._ports.backgroundDone();
            return me.slideTo(int(SetupStep::Signin));
        }
        return me.slideTo(int(SetupStep::Notifications));  // rolled back: the app's own core again
    case Back:
        if (me._step == int(SetupStep::BackgroundInstall))
        {
            me._taken = true;
            me._ports.leaveBackground();  // Background(false) leads back, once rolled back
            return me.handled();
        }
        if (backTarget(SetupStep(me._step), false) < 0)
            return me.handled();  // the first step: the system's
        me._taken = true;
        return me.slideTo(backTarget(SetupStep(me._step), false));
    default:
        return me.super(&Online);
    }
}

WizardFlow::Ret WizardFlow::Sliding(WizardFlow &me, const WizardEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me.after(kSlideMs, Settled);
        return me.handled();
    case Settled:
        return me.tran(&Ready);
    case Background:
        return me.defer();  // supd's end: once the step has come in
    case Next:
    case Go:
    case BgEnable:
    case BgSkip:
        return me.handled();  // a tap on the step going
    case Back:
        me._taken = me.backTaken();  // the key is ours, the step changes no faster
        return me.handled();
    default:
        return me.super(&Online);
    }
}

WizardFlow::Ret WizardFlow::Offline(WizardFlow &me, const WizardEvent &e)
{
    switch (e.sig)
    {
    case Up:
        me._ports.palette(true);
        return me.slideTo(me._resume);  // a login step logs in again if the core is idle
    case Retry:
        return me.tran(&Rechecking);
    default:
        return me.super(&Shown);
    }
}

WizardFlow::Ret WizardFlow::Rechecking(WizardFlow &me, const WizardEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.spinner(true);
        me.after(kCheckMs, Checked);
        return me.handled();
    case Checked:
    {
        const bool up = me._ports.online();
        me._ports.spinner(false);
        if (!up)
            return me.tran(&Offline);
        me._ports.palette(true);
        return me.slideTo(me._resume);
    }
    case Retry:
        return me.handled();  // one check at a time
    case Up:
        me._ports.spinner(false);
        return me.super(&Offline);
    default:
        return me.super(&Offline);
    }
}

WizardFlow::Ret WizardFlow::Finishing(WizardFlow &me, const WizardEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.finish();
        return me.handled();
    case sup::hsm::Empty:
        return me.super(&Root);
    default:
        return me.handled();  // going: nothing holds it now (Signed again: not twice)
    }
}

}} // namespace sup::data
