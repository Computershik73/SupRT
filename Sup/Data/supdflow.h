#pragma once

// Installing and removing supd from inside Sup (Views/BackgroundSetupView,
// its header has the why: one core on sup.db, going back is a full removal)
// as a state machine (Data/hsm.h), host-tested in tst_supdflow. It was a
// Phase and three flags (_install, _leaving, _stopped) read again in every
// callback: the core onto the pipe, CMD Injector's run, the wait for supd on
// the pipe or gone, the core back - each an answer that comes later, now an
// event.
//
// Root
// ├─ Idle          Begin: install -> Choose; removal -> RollingBack (the
// │                rollback is the removal)
// ├─ Choose        auto or by hand (the in-process core open); Leave: done,
// │                false
// ├─ Installing    "stop": the run stops and it rolls back; Leave too
// │  ├─ Piping     the app onto the pipe (supd starts with no other core)
// │  └─ Running    installScript in CMD Injector
// ├─ WaitingUp     for supd on the pipe -> done, true
// ├─ ByHand        the commands to copy; "done" -> ManualWaiting
// ├─ ManualWaiting for supd on the pipe; none: ByHand again, said so
// ├─ RollingBack
// │  ├─ Removing     removeScript in CMD Injector
// │  ├─ WaitingGone  for supd gone from the pipe
// │  └─ Unpiping     the app's own core back: done (a removal: true; Leave:
// │                  false) or Choose again with the problem
// ├─ RemoveByHand  the removal failed: its commands to type; "done" ->
// │                HandGone. Until supd is gone the app's core stays shut
// └─ HandGone      for supd gone; Leave on a removal: done, false (it stays on)
//
// Leave anywhere marks it (Back waits for what runs); Finished comes once,
// from Idle's entry, with the machine already in Idle (a Begin from the
// handler runs next).
//
// Plain C++11, no WinRT. UI thread.

#include "Data/hsm.h"

namespace sup { namespace data {

// Which buttons the view shows (BackgroundSetupView::Show).
enum class SupdLook { Choose, Installing, Waiting, ByHand, RollingBack, RemoveByHand };

// What the view does. Every operation answers later with its event.
class SupdPorts
{
public:
    virtual ~SupdPorts() {}
    // hint, problem: string keys, nullptr hides.
    virtual void show(SupdLook look, const wchar_t *hint, const wchar_t *problem) = 0;
    virtual bool canInstall() = 0;          // the script can be typed (says why not)
    virtual void toPipe() = 0;              // UseBackground(true) -> piped(ok)
    virtual void toCore() = 0;              // UseBackground(false) -> cored(ok)
    virtual void runInstall() = 0;          // -> ran(ok, connected)
    virtual void runRemove() = 0;           // -> ran(ok, connected)
    virtual void stopRun() = 0;             // the run under way stops (ran follows)
    virtual void waitUp() = 0;              // WaitForDaemon(true) -> waited(up)
    virtual void waitGone() = 0;            // WaitForDaemon(false) -> waited(gone)
    virtual void byHand(bool remove) = 0;   // the commands to copy, from the first
    virtual void showCommands() = 0;        // as far as copied
    virtual bool copied() = 0;              // any command copied by hand
    virtual void background(bool on) = 0;   // Settings
    virtual void finished(bool ok) = 0;
};

struct SupdEvent
{
    int sig;
    bool ok;
    bool connected;  // Ran: CMD Injector answered
    SupdEvent() : sig(0), ok(false), connected(false) {}
    explicit SupdEvent(int s, bool o = false, bool c = false) : sig(s), ok(o), connected(c) {}
};

class SupdFlow : public sup::hsm::Machine<SupdFlow, SupdEvent>
{
public:
    enum Sig { Begin, Auto, Manual, Stop, Done, Leave, Piped, Ran, Waited, Cored };

    explicit SupdFlow(SupdPorts &ports);

    void begin(bool install) { dispatch(SupdEvent(Begin, install)); }
    void autoInstall() { dispatch(SupdEvent(Auto)); }
    void manualInstall() { dispatch(SupdEvent(Manual)); }
    void stop() { dispatch(SupdEvent(Stop)); }
    void done() { dispatch(SupdEvent(Done)); }  // "done" after the commands typed
    void leave() { dispatch(SupdEvent(Leave)); }
    void piped(bool ok) { dispatch(SupdEvent(Piped, ok)); }
    void ran(bool ok, bool connected) { dispatch(SupdEvent(Ran, ok, connected)); }
    void waited(bool ok) { dispatch(SupdEvent(Waited, ok)); }
    void cored(bool ok) { dispatch(SupdEvent(Cored, ok)); }

    bool idle() const { return in(&Idle); }
    bool manual() const { return in(&ByHand) || in(&RemoveByHand); }

    static Ret Root(SupdFlow &me, const SupdEvent &e);
    static Ret Idle(SupdFlow &me, const SupdEvent &e);
    static Ret Choose(SupdFlow &me, const SupdEvent &e);
    static Ret Installing(SupdFlow &me, const SupdEvent &e);
    static Ret Piping(SupdFlow &me, const SupdEvent &e);
    static Ret Running(SupdFlow &me, const SupdEvent &e);
    static Ret WaitingUp(SupdFlow &me, const SupdEvent &e);
    static Ret ByHand(SupdFlow &me, const SupdEvent &e);
    static Ret ManualWaiting(SupdFlow &me, const SupdEvent &e);
    static Ret RollingBack(SupdFlow &me, const SupdEvent &e);
    static Ret Removing(SupdFlow &me, const SupdEvent &e);
    static Ret WaitingGone(SupdFlow &me, const SupdEvent &e);
    static Ret Unpiping(SupdFlow &me, const SupdEvent &e);
    static Ret RemoveByHand(SupdFlow &me, const SupdEvent &e);
    static Ret HandGone(SupdFlow &me, const SupdEvent &e);

private:
    Ret rollBack(const wchar_t *problem, bool changed);
    Ret end(bool ok);

    SupdPorts &_ports;
    bool _install;   // Begin's
    bool _leaving;   // Leave came: done(false) once rolled back
    bool _stopped;   // "stop": the rollback says no problem
    bool _manual;    // Piping: by hand
    bool _changed;   // RollingBack: something to remove (else only the core back)
    bool _ended;     // Idle's entry says Finished
    bool _ok;
    const wchar_t *_problem;  // key: why the install rolled back, shown after
};

}} // namespace sup::data
