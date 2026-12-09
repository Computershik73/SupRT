#pragma once

// A hierarchical state machine (spec 2026-11-27-state-machine-design.md §4):
// what the app does over time - what is started, what waits for an answer -
// as states and transitions instead of flags and checks. The flags of the call
// code (_acting, _hangupWanted, starting / restarting / afterStart...) raced:
// a stop came while a start was in flight (the camera, 2026-11-18).
//
// Shaped after Samek's QHsm (QP/QEP): a state is a plain function
// (me, event) -> Ret, and what it does not handle goes to its parent
// (super). Plain function pointers, not pointers to members: MSVC sizes those
// by whether the class was complete where the type was formed. The rest is
// UML/SCXML statecharts and Erlang's gen_statem:
// - entry and exit actions (signals Entry, Exit), run in the order of a
//   transition through the least common ancestor;
// - a transition leaves only what it must: the current state and its
//   ancestors up to their common ancestor with the target, whichever state
//   took the event (statig's rule; UML's would leave everything under that
//   state - Root routing a call's phase left Live and entered it again). A
//   transition to the state that took the event, or to the current one,
//   leaves and enters it again (a state timer restarts so). No nested initial transitions: the target is
//   the state the machine will be in, a composite one too;
// - run to completion: an event dispatched while one is handled (from an
//   action, from a subscriber called by one) is queued, never nested;
// - defer: the event waits and comes back, in its order, at the next change
//   of state (gen_statem's postpone);
// - after(ms, sig): sig once ms passed, if the state that asked has not been
//   left since - leaving it drops the timer. The owner gives the clock
//   (setScheduler): nothing is cancelled there, a late call is dropped by the
//   state's entry stamp, or by a weak reference once the machine is gone.
//
// An Event is the owner's struct with an int `sig` and a default constructor;
// the owner's signals start at 0, the negative ones are the machine's. A
// handler's default branch is always `return me.super(&Parent)` (0: the top):
// that is how the machine learns the tree (signal Empty).
//
// Plain C++11 (MSVC 2013), no WinRT. One thread, no lock.

#include <assert.h>

#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace sup { namespace hsm {

enum Reserved { Entry = -1, Exit = -2, Empty = -3 };

// Only through the machine's handled / tran / super / defer.
enum Ret { RetHandled, RetTran, RetSuper, RetDefer };

// "Call fire once ms have passed", on the machine's thread.
typedef std::function<void(int ms, std::function<void()> fire)> Scheduler;

template <class Owner, class Event>
class Machine
{
public:
    typedef sup::hsm::Ret Ret;
    typedef Ret (*State)(Owner &me, const Event &e);

    explicit Machine(State initial)
        : _state(0), _initial(initial), _next(0), _handling(0), _busy(false), _stamp(0),
          _life(std::make_shared<char>(0))
    {
    }

    // Enters the initial state, its ancestors first.
    void start()
    {
        assert(_state == 0);
        Busy busy(*this);
        std::vector<State> chain = chainOf(_initial);
        for (size_t i = chain.size(); i-- > 0;)
            enter(chain[i]);
        _state = _initial;
        trace(0, _initial, Entry);
        drain();
    }

    void dispatch(const Event &e)
    {
        _queue.push_back(e);
        if (_busy)
            return;  // run to completion: after the one being handled
        Busy busy(*this);
        drain();
    }

    // s is the current state or one of its ancestors.
    bool in(State s) const
    {
        Machine &self = const_cast<Machine &>(*this);
        for (State t = _state; t != 0; t = self.parentOf(t))
            if (t == s)
                return true;
        return false;
    }

    State state() const { return _state; }

    void setScheduler(Scheduler s) { _scheduler = s; }
    // A line for every transition ("Ringing -> Answering on 3"): the phone's log.
    void setTrace(std::function<void(const std::string &)> t) { _trace = t; }

protected:
    Ret handled() { return RetHandled; }
    Ret tran(State target)
    {
        _next = target;
        return RetTran;
    }
    Ret super(State parent)
    {
        _next = parent;
        return RetSuper;
    }
    Ret defer() { return RetDefer; }

    // After the event being handled (and those queued before).
    void post(const Event &e) { _queue.push_back(e); }

    // sig once ms passed, while the state whose handler asks is not left.
    void after(int ms, int sig)
    {
        const State owner = _handling;
        const unsigned stamp = stampOf(owner);
        assert(_scheduler && stamp != 0);
        if (!_scheduler || stamp == 0)
            return;
        std::weak_ptr<char> life = _life;
        Machine *self = this;
        _scheduler(ms, [life, self, owner, stamp, sig]()
        {
            if (life.expired() || self->stampOf(owner) != stamp)
                return;  // the machine is gone, or the state was left since
            Event e;
            e.sig = sig;
            self->dispatch(e);
        });
    }

    void name(State s, const char *n) { _names.push_back(std::make_pair(s, n)); }

private:
    Machine(const Machine &);
    Machine &operator=(const Machine &);

    struct Busy
    {
        Machine &m;
        explicit Busy(Machine &machine) : m(machine) { m._busy = true; }
        ~Busy() { m._busy = false; }
    };

    Owner &owner() { return static_cast<Owner &>(*this); }

    State parentOf(State s)
    {
        Event e;
        e.sig = Empty;
        const State next = _next;
        const Ret r = s(owner(), e);
        const State parent = r == RetSuper ? _next : 0;
        _next = next;
        return parent;
    }

    // s, its parent, ... up to the top.
    std::vector<State> chainOf(State s)
    {
        std::vector<State> chain;
        for (; s != 0; s = parentOf(s))
            chain.push_back(s);
        return chain;
    }

    unsigned stampOf(State s) const
    {
        for (size_t i = 0; i < _entered.size(); ++i)
            if (_entered[i].first == s)
                return _entered[i].second;
        return 0;
    }

    void drain()
    {
        while (!_queue.empty())
        {
            Event e = _queue.front();
            _queue.pop_front();
            process(e);
        }
    }

    void process(const Event &e)
    {
        for (State s = _state; s != 0;)
        {
            _handling = s;
            const Ret r = s(owner(), e);
            _handling = 0;
            if (r == RetSuper)
            {
                s = _next;
                continue;
            }
            if (r == RetDefer)
                _deferred.push_back(e);
            else if (r == RetTran)
                transit(s, _next, e.sig);
            return;
        }
        // Nobody's: ignored.
    }

    void transit(State source, State target, int sig)
    {
        const std::vector<State> up = chainOf(target);
        State lca = 0;
        if (source == target || _state == target)
        {
            lca = parentOf(target);  // to itself: left and entered again
        }
        else
        {
            for (State s = _state; s != 0 && lca == 0; s = parentOf(s))
                for (size_t i = 0; i < up.size(); ++i)
                    if (up[i] == s)
                        lca = s;
        }
        const State from = _state;
        for (State s = _state; s != 0 && s != lca; s = parentOf(s))
            leave(s);
        size_t k = up.size();
        for (size_t i = 0; i < up.size(); ++i)
            if (up[i] == lca)
                k = i;
        while (k-- > 0)
            enter(up[k]);
        _state = target;
        trace(from, target, sig);
        // The deferred ones come back first, in their order.
        _queue.insert(_queue.begin(), _deferred.begin(), _deferred.end());
        _deferred.clear();
    }

    void enter(State s)
    {
        _entered.push_back(std::make_pair(s, ++_stamp));
        Event e;
        e.sig = Entry;
        _handling = s;
        const Ret r = s(owner(), e);
        _handling = 0;
        assert(r != RetTran);  // no transition from an entry action
        (void) r;
    }

    void leave(State s)
    {
        Event e;
        e.sig = Exit;
        _handling = s;
        const Ret r = s(owner(), e);
        _handling = 0;
        assert(r != RetTran);
        (void) r;
        for (size_t i = 0; i < _entered.size(); ++i)
        {
            if (_entered[i].first == s)
            {
                _entered.erase(_entered.begin() + i);  // its timers are dropped
                break;
            }
        }
    }

    const char *nameOf(State s) const
    {
        if (s == 0)
            return "-";
        for (size_t i = 0; i < _names.size(); ++i)
            if (_names[i].first == s)
                return _names[i].second;
        return "?";
    }

    void trace(State from, State to, int sig)
    {
        if (_trace)
            _trace(std::string(nameOf(from)) + " -> " + nameOf(to) + " on " + std::to_string(sig));
    }

    State _state;
    State _initial;
    State _next;      // what tran / super said
    State _handling;  // whose handler runs: after() belongs to it
    bool _busy;
    unsigned _stamp;
    std::vector<std::pair<State, unsigned> > _entered;  // the active states, with their entry's stamp
    std::deque<Event> _queue;
    std::vector<Event> _deferred;
    Scheduler _scheduler;
    std::function<void(const std::string &)> _trace;
    std::vector<std::pair<State, const char *> > _names;
    std::shared_ptr<char> _life;
};

}} // namespace sup::hsm
