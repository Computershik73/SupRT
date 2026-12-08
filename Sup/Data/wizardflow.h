#pragma once

// The setup wizard over time (spec 2026-11-27-state-machine-design.md, the
// rest of the app moving onto Data/hsm.h): SetupPage's modes as a state
// machine, host-tested in tst_wizardflow. They were flags - _shown, _busy,
// _finishing, _resumeStep - and chains of the page's timers: a step change
// asked for while one slid was dropped (a tap) or polled for every 0.1 s
// (supd's install ending, GoToWhenFree).
//
// Root            the core Open (Signed) -> Finishing, from anywhere
// ├─ Intro        a moment of the black after the splash; after 0.3 s ->
//                 Checking
// ├─ Checking     entry: the ring; after 1.2 s the network decides, the
// │               background grows from the ring onto the first step or
// │               onto "no network"
// ├─ Shown        the steps are on screen
// │  ├─ Online    the network gone -> Offline (not while supd installs: CMD
// │  │  │         Injector is local, the install goes on offline and its
// │  │  │         end must not move the wizard from under "no network")
// │  │  ├─ Ready     taps change the step (a slide) -> Sliding
// │  │  └─ Sliding   after 0.47 s (the old step away, the new one in) ->
// │  │               Ready. Taps are dropped (the button tapped is on the
// │  │               step going); supd's end waits (defer)
// │  └─ Offline   "no network"; back to the step it covered when the
// │     │         network comes; Back is the system's (the app closes)
// │     └─ Rechecking  a tap's check: the ring for 1.2 s
// └─ Finishing    entry: the steps fade, the background closes, the main
//                 page takes over; nothing else is heard
//
// The step shown is data (step()), not a state: the steps differ in what a
// tap does there, not in time. Which step comes first and where Back goes
// stay pure functions (Data/setupflow firstStep / backTarget), as what the
// QR and phone steps show (LoginFlow).
//
// Plain C++11, no WinRT. UI thread.

#include "Data/hsm.h"
#include "Data/setupflow.h"

namespace sup { namespace data {

// What the wizard does (SetupPage).
class WizardPorts
{
public:
    virtual ~WizardPorts() {}
    virtual void intro() = 0;                    // the step's header hidden till it enters
    virtual void spinner(bool on) = 0;           // the ring while the network is checked
    virtual bool online() = 0;                   // the network now
    virtual void reveal(bool up, int step) = 0;  // the background grows from the ring, the step enters
    virtual void palette(bool up) = 0;           // Sup's colours or the error's
    virtual void slide(int from, int to) = 0;    // the old step away, the new one in
    virtual void enterLogin() = 0;               // the QR or phone step entered: log in if idle
    virtual void probeInjector() = 0;            // the notifications step: can supd be installed
    virtual void saveLanguage() = 0;
    virtual void beginBackground() = 0;          // supd's install starts
    virtual void leaveBackground() = 0;          // its rollback: Background(false) follows
    virtual void skipBackground() = 0;           // no supd: the preferences are done
    virtual void backgroundDone() = 0;           // installed: the preferences are done
    virtual void finish() = 0;
};

struct WizardEvent
{
    int sig;
    int step;  // Go: where; Background: true when installed
    WizardEvent() : sig(0), step(0) {}
    explicit WizardEvent(int s, int at = 0) : sig(s), step(at) {}
};

class WizardFlow : public sup::hsm::Machine<WizardFlow, WizardEvent>
{
public:
    enum Sig { Check, Checked, Settled, Next, Go, BgEnable, BgSkip, Background, Back, Up, Down, Retry, Signed };
    static const int kOffline = 6;  // "no network", the last of the page's steps
    static const int kIntroMs = 300;
    static const int kCheckMs = 1200;
    static const int kSlideMs = 470;

    explicit WizardFlow(WizardPorts &ports);

    // Before start(): the step the wizard opens on (firstStep).
    void open(int step) { _step = step; }
    void next() { dispatch(WizardEvent(Next)); }
    void go(int step) { dispatch(WizardEvent(Go, step)); }  // a tap: QR, phone
    void enableBackground() { dispatch(WizardEvent(BgEnable)); }
    void skipBackground() { dispatch(WizardEvent(BgSkip)); }
    void backgroundFinished(bool ok) { dispatch(WizardEvent(Background, ok ? 1 : 0)); }
    // Back, the key's or the page's: true when the wizard took it.
    bool back();
    void network(bool up) { dispatch(WizardEvent(up ? Up : Down)); }
    void retry() { dispatch(WizardEvent(Retry)); }
    void signedIn() { dispatch(WizardEvent(Signed)); }

    int step() const { return _step; }
    bool shown() const { return in(&Shown); }

    static Ret Root(WizardFlow &me, const WizardEvent &e);
    static Ret Intro(WizardFlow &me, const WizardEvent &e);
    static Ret Checking(WizardFlow &me, const WizardEvent &e);
    static Ret Shown(WizardFlow &me, const WizardEvent &e);
    static Ret Online(WizardFlow &me, const WizardEvent &e);
    static Ret Ready(WizardFlow &me, const WizardEvent &e);
    static Ret Sliding(WizardFlow &me, const WizardEvent &e);
    static Ret Offline(WizardFlow &me, const WizardEvent &e);
    static Ret Rechecking(WizardFlow &me, const WizardEvent &e);
    static Ret Finishing(WizardFlow &me, const WizardEvent &e);

private:
    Ret slideTo(int step);  // the step changes: a slide, then Sliding
    bool backTaken() const;

    WizardPorts &_ports;
    int _step;
    int _resume;  // the step "no network" covers
    bool _taken;  // the last Back was the wizard's
};

}} // namespace sup::data
