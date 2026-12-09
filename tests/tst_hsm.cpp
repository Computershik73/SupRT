// The state machine's rules (Data/hsm.h): transitions through the least common
// ancestor, local transitions, defer, run to completion, state timers.

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "Data/hsm.h"

namespace {

enum Sig { Go = 0, Up, Self, Hold, Kick, Ping, Arm, Tick };

struct Ev
{
    int sig;
    int n;
    Ev() : sig(0), n(0) {}
    Ev(int s, int v = 0) : sig(s), n(v) {}
};

// Top
// ├─ A
// │  ├─ A1
// │  └─ A2
// └─ B
//    └─ B1
struct M : sup::hsm::Machine<M, Ev>
{
    std::vector<std::string> log;
    std::vector<std::pair<int, std::function<void()> > > timers;

    M() : Machine(&A1)
    {
        setScheduler([this](int ms, std::function<void()> fire) { timers.push_back(std::make_pair(ms, fire)); });
    }

    void fire(size_t i)
    {
        std::function<void()> f = timers[i].second;
        f();
    }

    static Ret A(M &me, const Ev &e)
    {
        switch (e.sig)
        {
        case sup::hsm::Entry: me.log.push_back("A+"); return me.handled();
        case sup::hsm::Exit: me.log.push_back("A-"); return me.handled();
        case Up: return me.tran(&A);
        case Go: return me.tran(&B1);
        case Ping: return me.tran(&A1);  // from the parent, to the current one
        default: return me.super(0);
        }
    }
    static Ret A1(M &me, const Ev &e)
    {
        switch (e.sig)
        {
        case sup::hsm::Entry: me.log.push_back("A1+"); return me.handled();
        case sup::hsm::Exit: me.log.push_back("A1-"); return me.handled();
        case Self: return me.tran(&A1);
        case Kick: return me.tran(&A2);
        case Hold: return me.defer();
        case Arm: me.after(100, Tick); return me.handled();
        case Tick: me.log.push_back("tick"); return me.handled();
        default: return me.super(&A);
        }
    }
    static Ret A2(M &me, const Ev &e)
    {
        switch (e.sig)
        {
        case sup::hsm::Entry:
            me.log.push_back("A2+");
            me.dispatch(Ev(Ping));  // queued: A2's entry ends first
            me.log.push_back("A2+end");
            return me.handled();
        case sup::hsm::Exit: me.log.push_back("A2-"); return me.handled();
        case Ping: me.log.push_back("ping"); return me.handled();
        case Hold: me.log.push_back("hold" + std::to_string(e.n)); return me.handled();
        default: return me.super(&A);
        }
    }
    static Ret B(M &me, const Ev &e)
    {
        switch (e.sig)
        {
        case sup::hsm::Entry: me.log.push_back("B+"); return me.handled();
        case sup::hsm::Exit: me.log.push_back("B-"); return me.handled();
        default: return me.super(0);
        }
    }
    static Ret B1(M &me, const Ev &e)
    {
        switch (e.sig)
        {
        case sup::hsm::Entry: me.log.push_back("B1+"); return me.handled();
        case sup::hsm::Exit: me.log.push_back("B1-"); return me.handled();
        case Up: return me.tran(&B);
        default: return me.super(&B);
        }
    }
};

std::string Joined(const std::vector<std::string> &v)
{
    std::string s;
    for (size_t i = 0; i < v.size(); ++i)
        s += (i ? " " : "") + v[i];
    return s;
}

} // namespace

TEST(Hsm, StartEntersFromTheTop)
{
    M m;
    m.start();
    EXPECT_EQ("A+ A1+", Joined(m.log));
    EXPECT_TRUE(m.in(&M::A1));
    EXPECT_TRUE(m.in(&M::A));
    EXPECT_FALSE(m.in(&M::B));
}

TEST(Hsm, TransitionThroughTheCommonAncestor)
{
    M m;
    m.start();
    m.log.clear();
    m.dispatch(Ev(Go));  // handled by A, from A1
    EXPECT_EQ("A1- A- B+ B1+", Joined(m.log));
    EXPECT_EQ(&M::B1, m.state());
}

TEST(Hsm, SiblingsLeaveOnlyThemselves)
{
    M m;
    m.start();
    m.log.clear();
    m.dispatch(Ev(Kick));
    EXPECT_EQ("A1- A2+ A2+end ping", Joined(m.log));  // run to completion: the Ping after the entry
}

TEST(Hsm, ToItselfLeavesAndEnters)
{
    M m;
    m.start();
    m.log.clear();
    m.dispatch(Ev(Self));
    EXPECT_EQ("A1- A1+", Joined(m.log));
}

TEST(Hsm, ToOwnAncestorIsLocal)
{
    M m;
    m.start();
    m.dispatch(Ev(Go));
    m.log.clear();
    m.dispatch(Ev(Up));  // B1 -> B: B is not left
    EXPECT_EQ("B1-", Joined(m.log));
    EXPECT_EQ(&M::B, m.state());
}

TEST(Hsm, ToItselfFromAParentLeavesTheChild)
{
    M m;
    m.start();
    m.log.clear();
    m.dispatch(Ev(Up));  // A's own Up -> A, from A1: A1 and A left, A entered
    EXPECT_EQ("A1- A- A+", Joined(m.log));
    EXPECT_EQ(&M::A, m.state());
}

TEST(Hsm, UnhandledIsIgnored)
{
    M m;
    m.start();
    m.dispatch(Ev(Go));
    m.log.clear();
    m.dispatch(Ev(Ping));  // B1 has no Ping, nor has B
    EXPECT_TRUE(m.log.empty());
    EXPECT_EQ(&M::B1, m.state());
}

TEST(Hsm, ToTheCurrentStateFromAParentEntersItAgain)
{
    M m;
    m.start();
    m.log.clear();
    m.dispatch(Ev(Ping));  // A's tran to A1, while in A1
    EXPECT_EQ("A1- A1+", Joined(m.log));
}

TEST(Hsm, DeferredComeBackInOrderAfterAChange)
{
    M m;
    m.start();
    m.dispatch(Ev(Hold, 1));
    m.dispatch(Ev(Hold, 2));
    m.log.clear();
    m.dispatch(Ev(Kick));
    EXPECT_EQ("A1- A2+ A2+end hold1 hold2 ping", Joined(m.log));
}

TEST(Hsm, TimerFiresWhileItsStateStays)
{
    M m;
    m.start();
    m.dispatch(Ev(Arm));
    ASSERT_EQ(1u, m.timers.size());
    EXPECT_EQ(100, m.timers[0].first);
    m.log.clear();
    m.fire(0);
    EXPECT_EQ("tick", Joined(m.log));
}

TEST(Hsm, TimerDroppedWhenItsStateIsLeft)
{
    M m;
    m.start();
    m.dispatch(Ev(Arm));
    m.dispatch(Ev(Self));  // left and entered again: a new stamp
    m.log.clear();
    m.fire(0);
    EXPECT_TRUE(m.log.empty());
}

TEST(Hsm, TimerOfAGoneMachineDoesNothing)
{
    std::function<void()> late;
    {
        M m;
        m.start();
        m.dispatch(Ev(Arm));
        late = m.timers[0].second;
    }
    late();  // no crash, nothing to tell
}
